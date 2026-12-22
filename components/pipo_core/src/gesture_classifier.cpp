#include "pipo/gesture_classifier.hpp"

#include <algorithm>
#include <cmath>

namespace pipo {

namespace {

// Below these the bot counts as resting; a window closes once everything
// has stayed under them for kQuietMs.
constexpr float kQuietGyroDps = 30.0f;
constexpr float kQuietG = 0.08f;
// |a| - 1g beyond this is a push (lift) or a drop.
constexpr float kLiftG = 0.10f;
constexpr uint32_t kDropMs = 60;
// A push this soon after a drop is Pipo being set down, not lifted.
constexpr uint32_t kDropWindowMs = 600;
// Time constants of the gravity estimate (fast: strips gravity from jolts
// while tilting) and the resting tilt (slow: the pose Pipo sits in).
constexpr float kGravityTauMs = 150.0f;
constexpr float kRestTauMs = 600.0f;
constexpr float kMaxScore = 4.0f;
// |a| below this is free fall (a toss or a drop).
constexpr float kFreeFallG = 0.35f;
// A slow spin turns well under the shake trigger.
constexpr float kSpinTriggerDps = 60.0f;
// Soft reversals (turns changing direction above this, softer than a
// shake) only feed the gdbg readout now that rock is retired.
constexpr float kRockDps = 30.0f;
// Share of the window the sensor must be held for a hug.
constexpr float kHeldShare = 0.6f;

float abs_tilt(const ImuSample& s) { return std::max(std::fabs(s.pitch), std::fabs(s.roll)); }

// Shaking is back-and-forth; a single swing (lifting, a nudge) is not.
float shake_factor(int reversals) {
    if (reversals >= 4) return 1.0f;
    if (reversals == 3) return 0.85f;
    if (reversals == 2) return 0.6f;
    return 0.35f;
}

}  // namespace

void GestureClassifier::reset() {
    sampling_ = false;
    // The IMU may have slept; take fresh baselines from the next sample.
    have_baseline_ = false;
    last_ms_ = 0;
    drop_run_ms_ = last_drop_ms_ = 0;
}

void GestureClassifier::open_window(uint32_t now_ms, bool touch) {
    sampling_ = true;
    start_ms_ = now_ms;
    last_activity_ms_ = now_ms;
    ref_tilt_ = rest_tilt_;  // resting tilt, from before the motion started
    peak_gyro_ = peak_z_ = peak_xy_ = peak_tilt_ = 0.0f;
    lift_run_ms_ = lift_ms_ = 0;
    strong_ms_ = 0;
    dropped_first_ = false;
    free_fall_run_ms_ = 0;
    free_fall_ = false;
    yaw_deg_ = 0.0f;
    started_upside_down_ = grav_[2] < -0.5f;
    samples_ = touch_samples_ = 0;
    taps_ = 0;
    touched_ = touch;
    for (auto& r : rev_g_) r = Reversals{};
    for (auto& r : rev_a_) r = Reversals{};
    for (auto& r : rev_soft_) r = Reversals{};
}

GestureDecision GestureClassifier::update(uint32_t now_ms, const ImuSample* imu, bool touch,
                                          const GestureThresholds& t, bool armed) {
    // Batched IMU samples are back-dated from the frame time, so two batches
    // can overlap by a millisecond or two; never let dt go negative.
    const int32_t since = static_cast<int32_t>(now_ms - last_ms_);
    const uint32_t dt = last_ms_ == 0 ? 5U : static_cast<uint32_t>(std::clamp<int32_t>(since, 1, 200));
    last_ms_ = now_ms;

    const bool rising = touch && !was_touch_;
    const bool falling = !touch && was_touch_;
    if (rising) press_ms_ = now_ms;
    const bool tap = falling && now_ms - press_ms_ <= kTapMaxMs;
    was_touch_ = touch;

    float norm_dev = 0.0f;
    float tilt = 0.0f;
    gyro_ = lin_z_ = lin_xy_ = 0.0f;
    float lin_x = 0.0f, lin_y = 0.0f;
    if (imu != nullptr) {
        const float a[3] = {imu->ax, imu->ay, imu->az};
        if (!have_baseline_) {
            std::copy(a, a + 3, grav_);
            rest_tilt_ = abs_tilt(*imu);
            have_baseline_ = true;
        }
        lin_x = a[0] - grav_[0];
        lin_y = a[1] - grav_[1];
        const float lz = a[2] - grav_[2];
        const float k = static_cast<float>(dt) / (static_cast<float>(dt) + kGravityTauMs);
        for (int i = 0; i < 3; ++i) grav_[i] += k * (a[i] - grav_[i]);

        gyro_ = std::sqrt(imu->gx * imu->gx + imu->gy * imu->gy + imu->gz * imu->gz);
        lin_z_ = std::fabs(lz);
        lin_xy_ = std::sqrt(lin_x * lin_x + lin_y * lin_y);
        // |a| ignores orientation, so a lift reads the same at any tilt.
        norm_dev = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]) - 1.0f;
        tilt = abs_tilt(*imu);

        // Tracked outside windows too: lowering Pipo starts gently, and the
        // window may only open on the push that stops it.
        if (norm_dev < -kLiftG) {
            drop_run_ms_ += dt;
            if (drop_run_ms_ >= kDropMs) last_drop_ms_ = now_ms;
        } else {
            drop_run_ms_ = 0;
        }
    }

    if (!sampling_) {
        if (imu != nullptr) {
            const float k = static_cast<float>(dt) / (static_cast<float>(dt) + kRestTauMs);
            rest_tilt_ += k * (tilt - rest_tilt_);
        }
        if (!armed) return {};
        const bool trigger = rising || gyro_ > std::min(0.5f * t.shake_dps, kSpinTriggerDps) || lin_z_ > 0.6f * t.pat_g ||
                             lin_xy_ > 0.6f * t.swipe_g || tilt - rest_tilt_ > 0.4f * t.pickup_deg ||
                             std::fabs(norm_dev) > 1.5f * kLiftG;
        if (!trigger) return {};
        open_window(now_ms, touch);
    }

    ++samples_;
    if (touch) {
        ++touch_samples_;
        touched_ = true;
    }
    if (tap) ++taps_;
    peak_gyro_ = std::max(peak_gyro_, gyro_);
    peak_z_ = std::max(peak_z_, lin_z_);
    peak_xy_ = std::max(peak_xy_, lin_xy_);
    if (imu != nullptr) {
        // Only tilting away from rest counts, so setting Pipo back down
        // does not read as a pickup.
        peak_tilt_ = std::max(peak_tilt_, tilt - ref_tilt_);

        // A lift pushes up first (|a| > 1g) and then slows down; lowering
        // does the opposite, so a recent drop rules the lift out.
        if (norm_dev > kLiftG) {
            lift_run_ms_ += dt;
            if (lift_ms_ < kLiftMs && lift_run_ms_ >= kLiftMs && last_drop_ms_ != 0 &&
                now_ms - last_drop_ms_ < kDropWindowMs) {
                dropped_first_ = true;
            }
            lift_ms_ = std::max(lift_ms_, lift_run_ms_);
        } else {
            lift_run_ms_ = 0;
        }

        if (std::max(lin_z_, lin_xy_) > 0.5f * t.pat_g) strong_ms_ += dt;

        if (norm_dev < kFreeFallG - 1.0f) {
            free_fall_run_ms_ += dt;
            if (free_fall_run_ms_ >= kFreeFallMs) free_fall_ = true;
        } else {
            free_fall_run_ms_ = 0;
        }
        yaw_deg_ += imu->gz * static_cast<float>(dt) * 0.001f;

        const float hg = 0.4f * t.shake_dps;
        rev_g_[0].feed(imu->gx, hg);
        rev_g_[1].feed(imu->gy, hg);
        rev_g_[2].feed(imu->gz, hg);
        rev_soft_[0].feed(imu->gx, kRockDps);
        rev_soft_[1].feed(imu->gy, kRockDps);
        rev_soft_[2].feed(imu->gz, kRockDps);
        const float ha = std::max(0.2f, 0.5f * t.swipe_g);
        rev_a_[0].feed(lin_x, ha);
        rev_a_[1].feed(lin_y, ha);
    }

    // A press counts as activity while it can still be a tap; a longer hold
    // only keeps the window open if Pipo moves.
    const bool tapping = touch && now_ms - press_ms_ <= kTapMaxMs;
    const bool active = tapping || falling || gyro_ > kQuietGyroDps || lin_z_ > kQuietG || lin_xy_ > kQuietG ||
                        std::fabs(norm_dev) > kQuietG;
    if (active) last_activity_ms_ = now_ms;

    const uint32_t elapsed = now_ms - start_ms_;
    // Give the next tap of a multi-tap pat a chance to land.
    // One more tap than that makes it a double tap.
    const uint32_t quiet_needed = (taps_ > 0 && taps_ <= t.min_taps) ? kTapGapMs : kQuietMs;
    const uint32_t held_limit = t.menu_hold_ms > kMenuMarginMs + kMinWindowMs ? t.menu_hold_ms - kMenuMarginMs
                                                                                : kMinWindowMs;
    const bool held_long = touch && now_ms - press_ms_ >= held_limit && elapsed >= kMinWindowMs;
    if ((elapsed >= kMinWindowMs && now_ms - last_activity_ms_ >= quiet_needed) || elapsed >= kMaxWindowMs ||
        held_long) {
        sampling_ = false;
        if (imu != nullptr) rest_tilt_ = tilt;  // the new resting pose
        return decide(t, imu != nullptr);
    }
    return {};
}

GestureDecision GestureClassifier::decide(const GestureThresholds& t, bool has_imu) const {
    GestureDecision d;
    d.decided = true;

    int rev = 0;
    for (const auto& r : rev_g_) rev = std::max<int>(rev, r.count);
    for (const auto& r : rev_a_) rev = std::max<int>(rev, r.count);
    d.taps = taps_;
    d.reversals = static_cast<uint8_t>(std::min(rev, 255));
    {
        int soft = 0;
        for (const auto& r : rev_soft_) soft = std::max<int>(soft, r.count);
        d.soft_reversals = static_cast<uint8_t>(std::min(soft, 255));
    }
    d.window_ms = static_cast<uint16_t>(std::min<uint32_t>(last_ms_ - start_ms_, 65535));
    d.strong_ms = static_cast<uint16_t>(std::min<uint32_t>(strong_ms_, 65535));
    d.touch_pct = static_cast<uint8_t>(samples_ > 0 ? (100U * touch_samples_) / samples_ : 0);
    d.touched = touched_;
    d.peak_gyro = peak_gyro_;
    d.peak_z = peak_z_;
    d.peak_xy = peak_xy_;
    d.peak_tilt = peak_tilt_;
    d.yaw = yaw_deg_;

    // Free fall and turning upside down cannot happen by accident, and they
    // also look like a big pickup or a shake, so they win outright.
    // Toss (free fall) is retired: it fired on ordinary handling.
    const bool flipped = !started_upside_down_ && grav_[2] < -0.5f;
    if (has_imu && flipped) {
        d.kind = GestureKind::kFlip;
        d.confidence = 100;
        d.scores[static_cast<int>(d.kind)] = kMaxScore;
        return d;
    }

    const float touch_ratio = samples_ > 0 ? static_cast<float>(touch_samples_) / samples_ : 0.0f;
    const bool touch_ok = taps_ > 0 || (touched_ && touch_ratio >= t.touch_ratio);
    const uint8_t min_taps = std::max<uint8_t>(1, t.min_taps);

    float s[kGestureCount] = {};
    auto& pat = s[static_cast<int>(GestureKind::kPat)];
    auto& shake = s[static_cast<int>(GestureKind::kShake)];
    auto& swipe = s[static_cast<int>(GestureKind::kSwipe)];
    auto& pickup = s[static_cast<int>(GestureKind::kPickup)];
    auto& double_tap = s[static_cast<int>(GestureKind::kDoubleTap)];
    auto& knock = s[static_cast<int>(GestureKind::kKnock)];
    auto& hug = s[static_cast<int>(GestureKind::kHug)];
    const bool held = touched_ && touch_ratio >= kHeldShare;
    if (has_imu) {
        shake = std::max(peak_gyro_ / t.shake_dps, peak_xy_ / (2.0f * t.swipe_g)) * shake_factor(rev);
        if (touch_ok) swipe = peak_xy_ / t.swipe_g * (rev >= 4 ? 0.5f : 1.0f);
        const float lift = (!dropped_first_ && lift_ms_ >= kLiftMs) ? 1.2f : 0.0f;
        pickup = std::max(peak_tilt_ / t.pickup_deg, lift) * (rev >= 4 ? 0.6f : 1.0f);
        // A lift is a long push, not the short jolt of a pat.
        if (touch_ok && lift_ms_ < kLiftMs) pat = peak_z_ / t.pat_g;
        // Spin and rock are retired (unreliable on real hardware); their
        // GestureKind values stay reserved. Lifted while the head is held
        // is a hug.
        if (held && pickup >= 1.0f) {
            hug = pickup * 1.1f;
            pickup = 0.0f;
        }
        // A knock is one sharp jolt nobody is touching for. Only the strong
        // part is timed: the gravity filter rings on after any jolt.
        if (!touched_ && strong_ms_ <= kKnockMs && rev <= 2) {
            knock = std::max(peak_z_, peak_xy_) / t.pat_g;
        }
    }
    // Plain taps on the sensor, unless the body moved enough to be one of
    // the motion gestures.
    const bool moved = shake >= 1.0f || swipe >= 1.0f || pickup >= 1.0f || hug >= 1.0f;
    if (!moved && taps_ > min_taps) {
        double_tap = std::max(1.0f, pat);  // a firm double tap is still a double tap
        pat = 0.0f;
    } else if (!moved && taps_ >= min_taps) {
        pat = std::max(pat, 1.0f);
    }

    int win = 0;
    for (int i = 0; i < kGestureCount; ++i) {
        s[i] = std::min(s[i], kMaxScore);
        d.scores[i] = s[i];
        if (s[i] > s[win]) win = i;
    }
    float second = 0.0f;
    for (int i = 0; i < kGestureCount; ++i) {
        if (i != win) second = std::max(second, s[i]);
    }
    // A runner-up far below its own threshold is noise, not doubt.
    const float doubt = std::max(0.0f, second - 0.5f);
    d.confidence = s[win] > 0.0f ? static_cast<uint8_t>(std::lround(100.0f * s[win] / (s[win] + doubt))) : 0;
    if (s[win] >= 1.0f && d.confidence >= std::min<uint32_t>(t.confidence_pct, 100)) {
        d.kind = static_cast<GestureKind>(win);
    }
    return d;
}

}  // namespace pipo
