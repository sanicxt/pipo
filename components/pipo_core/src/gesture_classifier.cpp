#include "pipo/gesture_classifier.hpp"

#include <algorithm>
#include <cmath>

namespace pipo {

namespace {

constexpr float kDegToRad = 0.017453292f;
constexpr float kG = 9.80665f;
// A gyro reads ~0.1 dps of noise on a desk; a hand trembles at 2-10 dps.
// Smoothed rotation below this counts as still.
constexpr float kStillDps = 1.0f;
constexpr float kMotionTauS = 0.08f;
constexpr uint32_t kRestMs = 300;  // still this long: resting on something
// After resting, motion within this long can still be a pickup; after that
// Pipo has been in a hand for a while and a pickup is no longer news.
constexpr uint32_t kFreshMs = 3000;
// A window closes once everything stayed under these for kQuietMs.
constexpr float kQuietGyroDps = 30.0f;
constexpr float kQuietG = 0.08f;
constexpr float kMaxScore = 4.0f;
// Shakes are told from ringing by rhythm: a hand swings at 2-8 Hz, so its
// direction changes are >= 55 ms apart, and it keeps going for a while.
constexpr float kSwingLpHz = 10.0f;
constexpr uint32_t kSwingGapMs = 55;
constexpr uint32_t kShakeSpanMs = 250;
// Share of the window the sensor must be held for a hug.
constexpr float kHeldShare = 0.6f;
// A knock is this share of the pat threshold, gravity removed.
constexpr float kKnockShare = 0.5f;
// A swipe's low-passed push is this share of the swipe threshold, which
// stays in the units of a raw sideways jolt for the app and calibration.
constexpr float kPushShare = 0.6f;
constexpr uint32_t kDecayAfterMs = 150;
constexpr float kTapScore = 1.5f;
constexpr uint32_t kStruckMs = 60;

inline float dot3(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline void normalize3(float* v) {
    const float n = std::sqrt(dot3(v, v));
    if (n > 1e-6f) {
        v[0] /= n;
        v[1] /= n;
        v[2] /= n;
    }
}
inline float angle_deg(float cos_v) { return std::acos(std::clamp(cos_v, -1.0f, 1.0f)) / kDegToRad; }

}  // namespace

void GestureClassifier::reset() {
    sampling_ = false;
    confirming_ = false;
    // The IMU may have slept; take fresh baselines from the next sample.
    have_baseline_ = false;
    last_ms_ = 0;
    still_ms_ = 0;
    resting_ = false;
    fresh_ = false;
    upright_ms_ = 0;
    vel_ = height_ = 0.0f;
    motion_ = 0.0f;
}

// Upside down now, and upright not long ago: a flip can take longer than
// one window.
bool GestureClassifier::is_flipped(uint32_t now_ms) const {
    return up_[2] < -0.5f && upright_ms_ != 0 && now_ms - upright_ms_ < kFlipMs;
}

float GestureClassifier::last_tilt() const { return angle_deg(dot3(up_, rest_up_)); }

float GestureClassifier::last_horizontal() const {
    return std::sqrt(lp_[0] * lp_[0] + lp_[1] * lp_[1]) / kPushShare;
}

void GestureClassifier::track(const ImuSample& s, uint32_t now_ms, float dt) {
    const float a[3] = {s.ax, s.ay, s.az};
    const float an = std::max(std::sqrt(dot3(a, a)), 1e-3f);
    if (!have_baseline_) {
        for (int i = 0; i < 3; ++i) up_[i] = rest_up_[i] = an > 0.5f ? a[i] / an : (i == 2 ? 1.0f : 0.0f);
        g0_ = an > 0.5f ? an : 1.0f;
        motion_ = 0.0f;
        still_ms_ = 0;
        have_baseline_ = true;
    }
    const float w[3] = {s.gx - bias_[0], s.gy - bias_[1], s.gz - bias_[2]};
    gyro_ = std::sqrt(dot3(w, w));

    // Up is fixed in the world, so in the sensor frame it turns against the
    // rotation: du = -w x u.
    {
        const float k = kDegToRad * dt;
        const float wx = w[0] * k, wy = w[1] * k, wz = w[2] * k;
        const float u0 = up_[0], u1 = up_[1], u2 = up_[2];
        up_[0] = u0 - (wy * u2 - wz * u1);
        up_[1] = u1 - (wz * u0 - wx * u2);
        up_[2] = u2 - (wx * u1 - wy * u0);
        normalize3(up_);
    }

    // Capped, so stillness is seen soon after a fast turn ends rather than
    // once a huge square has decayed.
    motion_ += dt / (dt + kMotionTauS) * (std::min(gyro_ * gyro_, 100.0f) - motion_);

    const float lin[3] = {a[0] - up_[0] * g0_, a[1] - up_[1] * g0_, a[2] - up_[2] * g0_};
    vert_ = dot3(lin, up_);
    const float h[3] = {lin[0] - vert_ * up_[0], lin[1] - vert_ * up_[1], lin[2] - vert_ * up_[2]};
    horiz_ = std::sqrt(dot3(h, h));
    lin_ = std::sqrt(dot3(lin, lin));

    const bool still = motion_ < kStillDps * kStillDps && lin_ < 0.1f;
    const uint32_t dt_ms = static_cast<uint32_t>(dt * 1000.0f + 0.5f);
    still_ms_ = still ? still_ms_ + dt_ms : 0;
    const bool was_resting = resting_;
    resting_ = still_ms_ >= kRestMs;
    if (resting_) fresh_ = true;
    if (was_resting && !resting_) {
        rest_end_ms_ = now_ms;
        // Stillness is only seen to end a little late: replay the lift's
        // first push from the last ~150 ms.
        vel_ = height_ = 0.0f;
        for (int i = 0; i < kHist; ++i) {
            vel_ += vert_hist_[(hist_pos_ + i) % kHist] * kG * dt;
            height_ += vel_ * dt;
        }
    }
    if (fresh_ && !resting_ && now_ms - rest_end_ms_ > kFreshMs) fresh_ = false;
    if (up_[2] > 0.5f) upright_ms_ = now_ms;

    if (resting_) {
        // At rest the accelerometer is the truth: track it closely, learn
        // what 1 g reads, and what the gyro reads when nothing turns.
        const float k = dt / (dt + 0.2f);
        for (int i = 0; i < 3; ++i) up_[i] += k * (a[i] / an - up_[i]);
        normalize3(up_);
        // Per-axis scale errors make 1 g read differently in each pose, so
        // relearn it quickly at every rest: a few mg of error integrate to
        // centimetres of false lift.
        g0_ += dt / (dt + 0.3f) * (an - g0_);
        for (int i = 0; i < 3; ++i) rest_up_[i] = up_[i];
        if (still_ms_ > 1000) {
            const float kb = dt / (dt + 4.0f);
            bias_[0] += kb * (s.gx - bias_[0]);
            bias_[1] += kb * (s.gy - bias_[1]);
            bias_[2] += kb * (s.gz - bias_[2]);
        }
        vel_ = height_ = 0.0f;
    } else {
        // Moving: lean on the gyro. Nudge towards the accelerometer only
        // when it reads ~1 g (no push to mistake for gravity).
        if (std::fabs(an - g0_) < 0.05f && gyro_ < 60.0f) {
            const float k = dt / (dt + 3.0f);
            for (int i = 0; i < 3; ++i) up_[i] += k * (a[i] / an - up_[i]);
            normalize3(up_);
        }
        // Height since resting, leaking so sensor errors cannot pile up.
        vel_ += vert_ * kG * dt;
        vel_ -= vel_ * dt / 1.5f;
        height_ += vel_ * dt;
        height_ -= height_ * dt / 4.0f;
    }
    vert_hist_[hist_pos_] = vert_;
    hist_pos_ = static_cast<uint8_t>((hist_pos_ + 1) % kHist);

    const float klp = dt / (dt + 1.0f / (6.2831853f * kSwingLpHz));
    const float swing[5] = {lin[0], lin[1], w[0], w[1], w[2]};
    for (int i = 0; i < 5; ++i) lp_[i] += klp * (swing[i] - lp_[i]);
}

void GestureClassifier::open_window(uint32_t now_ms, bool touch) {
    sampling_ = true;
    start_ms_ = now_ms;
    last_activity_ms_ = now_ms;
    peak_gyro_ = peak_vert_ = peak_horiz_ = peak_push_ = peak_lin_ = late_lin_ = 0.0f;
    peak_ms_ = now_ms;
    strong_ms_ = 0;
    max_height_ = std::max(0.0f, height_);
    max_vel_ = std::max(0.0f, vel_);
    min_tilt_cos_ = end_tilt_cos_ = dot3(up_, rest_up_);
    flipped_ = false;
    rested_before_ = fresh_;
    struck_at_rest_ = jolted_ = false;
    yaw_deg_ = 0.0f;
    samples_ = touch_samples_ = 0;
    taps_ = 0;
    touched_ = touch;
    for (auto& r : rev_) r = Reversals{};
    for (auto& r : rev_any_) r = Reversals{};
}

GestureDecision GestureClassifier::update(uint32_t now_ms, const ImuSample* imu, bool touch,
                                          const GestureThresholds& t, bool armed) {
    // Batched IMU samples are back-dated from the frame time, so two batches
    // can overlap by a millisecond or two; never let dt go negative.
    const int32_t since = static_cast<int32_t>(now_ms - last_ms_);
    const uint32_t dt_ms = last_ms_ == 0 ? 5U : static_cast<uint32_t>(std::clamp<int32_t>(since, 1, 200));
    const float dt = static_cast<float>(dt_ms) * 0.001f;
    if (last_ms_ != 0 && since < 0) now_ms = last_ms_;  // elapsed times below are unsigned
    last_ms_ = now_ms;

    const bool rising = touch && !was_touch_;
    const bool falling = !touch && was_touch_;
    if (rising) press_ms_ = now_ms;
    const bool tap = falling && now_ms - press_ms_ <= kTapMaxMs;
    was_touch_ = touch;

    if (imu != nullptr) track(*imu, now_ms, dt);
    const float knock_g = kKnockShare * t.pat_g;

    if (confirming_) {
        // Held after a lift or tilt is a pickup; resting again is not, nor
        // is a rocking that dies down. A slow flip may only finish now.
        max_height_ = std::max(max_height_, height_);
        max_vel_ = std::max(max_vel_, vel_);
        flipped_ = imu != nullptr && is_flipped(now_ms);
        ++confirm_samples_;
        if (motion_ >= kStillDps * kStillDps) ++confirm_moving_;
        if (resting_ || flipped_ || now_ms - end_ms_ >= kConfirmMs) {
            confirming_ = false;
            const bool held = !resting_ && confirm_moving_ * 5 >= confirm_samples_ * 4;
            GestureDecision d = decide(t, imu != nullptr, held ? 1 : 2);
            if (d.kind == GestureKind::kPickup || d.kind == GestureKind::kHug || d.kind == GestureKind::kFlip) {
                fresh_ = false;
            }
            return d;
        }
        return {};
    }

    if (!sampling_) {
        if (!armed) return {};
        const bool trigger = rising || gyro_ > std::min(0.5f * t.shake_dps, 60.0f) || lin_ > 0.7f * knock_g ||
                             (fresh_ && height_ > 0.015f) ||
                             (fresh_ && !resting_ && dot3(up_, rest_up_) < std::cos(0.4f * t.pickup_deg * kDegToRad));
        if (!trigger) return {};
        open_window(now_ms, touch);
    }

    ++samples_;
    if (touch) {
        ++touch_samples_;
        touched_ = true;
    }
    if (tap) ++taps_;
    if (imu != nullptr) {
        peak_gyro_ = std::max(peak_gyro_, gyro_);
        peak_vert_ = std::max(peak_vert_, std::fabs(vert_));
        peak_horiz_ = std::max(peak_horiz_, horiz_);
        // Low-passed, so a tap's few-ms jolt counts for little and a
        // finger dragging Pipo along counts in full.
        peak_push_ = std::max(peak_push_, std::sqrt(lp_[0] * lp_[0] + lp_[1] * lp_[1]));
        if (lin_ > peak_lin_) {
            peak_lin_ = lin_;
            peak_ms_ = now_ms;
            late_lin_ = 0.0f;
        } else if (now_ms - peak_ms_ >= kDecayAfterMs) {
            late_lin_ = std::max(late_lin_, lin_);
        }
        if (lin_ > 0.5f * knock_g && !jolted_) {
            // A knock strikes a Pipo at rest out of the blue; a hand that
            // grabs it first ends the rest (it trembles) before it pushes.
            jolted_ = true;
            struck_at_rest_ = resting_ || now_ms - rest_end_ms_ < kStruckMs;
        }
        if (lin_ > 0.5f * knock_g && lin_ >= 0.5f * peak_lin_) strong_ms_ += dt_ms;
        max_height_ = std::max(max_height_, height_);
        max_vel_ = std::max(max_vel_, vel_);
        min_tilt_cos_ = std::min(min_tilt_cos_, dot3(up_, rest_up_));
        yaw_deg_ += (imu->gz - bias_[2]) * dt;

        const float hg = 0.4f * t.shake_dps;
        const float ha = 0.5f * t.swipe_g;
        for (int i = 0; i < 5; ++i) {
            const float h = i < 2 ? ha : hg;
            rev_[i].feed(lp_[i], h, now_ms, kSwingGapMs);
            rev_any_[i].feed(lp_[i], h, now_ms, 0);
        }
    }

    // A press counts as activity while it can still be a tap; a longer hold
    // only keeps the window open if Pipo moves.
    const bool tapping = touch && now_ms - press_ms_ <= kTapMaxMs;
    const bool active = tapping || falling || gyro_ > kQuietGyroDps || lin_ > kQuietG;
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
        end_ms_ = now_ms;
        end_tilt_cos_ = dot3(up_, rest_up_);
        flipped_ = imu != nullptr && is_flipped(now_ms);
        // Lifted or tilted off a rest: whether it was picked up shows once
        // the motion is over (held, or put back down).
        const float evidence = std::max(max_height_ * 100.0f / kLiftCm, angle_deg(min_tilt_cos_) / t.pickup_deg);
        if (imu != nullptr && rested_before_ && !flipped_ && evidence >= 0.6f && !held_long && taps_ == 0) {
            confirming_ = true;
            confirm_samples_ = confirm_moving_ = 0;
            return {};
        }
        GestureDecision d = decide(t, imu != nullptr, resting_ ? 2 : 0);
        if (d.kind == GestureKind::kFlip) fresh_ = false;
        return d;
    }
    return {};
}

GestureDecision GestureClassifier::decide(const GestureThresholds& t, bool has_imu, int support) const {
    GestureDecision d;
    d.decided = true;

    int rev = 0;
    uint32_t span = 0;
    for (const auto& r : rev_) {
        if (r.count > rev || (r.count == rev && r.span() > span)) {
            rev = r.count;
            span = r.span();
        }
    }
    int soft = 0;
    for (const auto& r : rev_any_) soft = std::max<int>(soft, r.count);
    const bool sustained = span >= kShakeSpanMs;
    d.taps = taps_;
    d.reversals = static_cast<uint8_t>(std::min(rev, 255));
    d.soft_reversals = static_cast<uint8_t>(std::min(soft, 255));
    d.window_ms = static_cast<uint16_t>(std::min<uint32_t>(end_ms_ - start_ms_, 65535));
    d.strong_ms = static_cast<uint16_t>(std::min<uint32_t>(strong_ms_, 65535));
    d.touch_pct = static_cast<uint8_t>(samples_ > 0 ? (100U * touch_samples_) / samples_ : 0);
    d.touched = touched_;
    d.rested_before = rested_before_;
    d.held_after = support == 1;
    d.peak_gyro = peak_gyro_;
    d.peak_z = peak_vert_;
    d.peak_xy = peak_horiz_;
    d.peak_tilt = angle_deg(min_tilt_cos_);
    d.yaw = yaw_deg_;
    d.lift_cm = max_height_ * 100.0f;
    d.push = peak_push_;
    d.peak_lin = peak_lin_;
    d.decay = peak_lin_ > 0.0f ? late_lin_ / peak_lin_ : 0.0f;

    // Turning upside down cannot happen by accident and looks like a big
    // pickup or shake on the way, so it wins outright.
    if (has_imu && flipped_) {
        d.kind = GestureKind::kFlip;
        d.confidence = 100;
        d.scores[static_cast<int>(d.kind)] = kMaxScore;
        return d;
    }

    const float touch_ratio = samples_ > 0 ? static_cast<float>(touch_samples_) / samples_ : 0.0f;
    const bool touch_ok = taps_ > 0 || (touched_ && touch_ratio >= t.touch_ratio);
    const uint8_t min_taps = std::max<uint8_t>(1, t.min_taps);
    const bool held_head = touched_ && touch_ratio >= kHeldShare;
    const float knock_g = kKnockShare * t.pat_g;

    float s[kGestureCount] = {};
    auto& pat = s[static_cast<int>(GestureKind::kPat)];
    auto& shake = s[static_cast<int>(GestureKind::kShake)];
    auto& swipe = s[static_cast<int>(GestureKind::kSwipe)];
    auto& pickup = s[static_cast<int>(GestureKind::kPickup)];
    auto& double_tap = s[static_cast<int>(GestureKind::kDoubleTap)];
    auto& knock = s[static_cast<int>(GestureKind::kKnock)];
    auto& hug = s[static_cast<int>(GestureKind::kHug)];
    if (has_imu) {
        const float lift = max_height_ * 100.0f / kLiftCm;
        // Back and forth, kept up: a hand. A single swing (a lift, a nudge)
        // or a surface ringing down is not a shake.
        float rhythm = 0.2f;
        if (rev >= 4 && sustained) rhythm = 1.0f;
        else if (rev >= 3 && sustained) rhythm = 0.85f;
        else if (rev >= 2) rhythm = 0.4f;
        shake = std::max(peak_gyro_ / t.shake_dps, peak_horiz_ / (2.0f * t.swipe_g)) * rhythm;
        // One finger dragging across: a single contact, pushing Pipo along,
        // more sideways than down (a tap mostly pushes down).
        if (touch_ok && taps_ <= 1 && lift < 0.5f) {
            swipe = peak_push_ / (kPushShare * t.swipe_g);
            if (peak_horiz_ < 0.6f * peak_vert_) swipe *= 0.5f;
            if (rev >= 3 && sustained) swipe *= 0.5f;
        }
        if (rested_before_ && support == 1 && taps_ == 0) {
            // Held now: how far it rose, or how far it stays tilted.
            const float tilt = angle_deg(dot3(up_, rest_up_)) / t.pickup_deg;
            pickup = std::max(lift, tilt) * (rev >= 3 && sustained ? 0.6f : 1.0f);
            if (held_head && pickup >= 1.0f) {
                hug = pickup * 1.1f;
                pickup = 0.0f;
            }
        }
        // A press without a clean tap (held a little long) still pats if it
        // jolts; taps are scored below.
        if (touch_ok && taps_ == 0 && lift < 0.5f) pat = peak_vert_ / t.pat_g;
        // A knock is one sharp jolt to a resting Pipo that nobody touches;
        // whatever rings on afterwards dies away. A hand sliding Pipo along
        // pushes for a while and keeps it moving.
        const bool slid = d.decay >= 0.5f && strong_ms_ >= 60;
        if (!touched_ && struck_at_rest_ && lift < 0.4f && !(rev >= 3 && sustained) && d.decay < 0.6f && !slid) {
            knock = std::min(peak_lin_ / knock_g, kMaxScore);
            if (strong_ms_ > kKnockMs) knock *= 0.6f;
        }
    }
    // Plain taps on the sensor, unless the body moved enough to be one of
    // the motion gestures. (Several taps already rule out a swipe.)
    const bool moved = shake >= 1.0f || swipe >= 1.0f || pickup >= 1.0f || hug >= 1.0f;
    // A tap is a clear event, so it beats motion that stayed under its own
    // threshold.
    if (!moved && taps_ > min_taps) {
        double_tap = kTapScore;
        pat = 0.0f;
    } else if (!moved && taps_ >= min_taps) {
        pat = kTapScore;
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
