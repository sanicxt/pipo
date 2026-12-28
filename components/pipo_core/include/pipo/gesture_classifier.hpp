#pragma once

#include <cstdint>

namespace pipo {

// Hardware-free gesture classifier, so it can be exercised on the host
// (tools/gesture_sim). GestureService feeds it IMU samples and the touch
// state.
//
// Between gestures it keeps track of how Pipo sits: gravity in the sensor
// frame (turned with the gyro, corrected from the accelerometer only while
// still, so pushes and shakes do not read as tilt), whether it rests on
// something (the gyro is dead still) or is held (a hand always trembles),
// and how high it has risen since it last rested. A window opens on the
// first sign of a gesture and closes once the motion settles; the window's
// features are then scored per gesture. A possible pickup is confirmed only
// once Pipo is seen held afterwards.

// Indices are part of the BLE API (`ga=<index>:<action>`, the order of the
// gesture map); append new gestures, never reorder.
enum class GestureKind : int8_t {
    kNone = -1,
    kPat = 0,
    kShake = 1,
    kSwipe = 2,
    kPickup = 3,
    kDoubleTap = 4,  // more taps than a pat needs
    kKnock = 5,      // a short jolt without touch (on Pipo or the desk)
    kSpin = 6,       // retired: never reported, value reserved
    kFlip = 7,       // ends up upside down
    kToss = 8,       // retired: never reported, value reserved
    kRock = 9,       // retired: never reported, value reserved
    kHug = 10,       // picked up while holding the head (touch + IMU)
};
constexpr int kGestureCount = 11;

struct ImuSample {
    float ax = 0.0f, ay = 0.0f, az = 1.0f;  // g, mount frame (z up at rest)
    float gx = 0.0f, gy = 0.0f, gz = 0.0f;  // deg/s
    float pitch = 0.0f, roll = 0.0f;        // deg (the driver's filter; not used here)
};

struct GestureThresholds {
    float shake_dps = 200.0f;    // gst: peak rotation rate of a shake
    float pat_g = 0.32f;         // gpt: jolt of a firm pat; a knock needs half of this
    float swipe_g = 0.45f;       // gvt: sideways jolt of a swipe
    float touch_ratio = 0.05f;   // gtt: share of the window the sensor must be touched
    float pickup_deg = 30.0f;    // gtd: tilt that, held afterwards, makes a pickup
    uint8_t min_taps = 1;        // taps that count as a pat on their own
    uint32_t confidence_pct = 70;  // cf: how clearly the winner must beat the rest
    uint32_t menu_hold_ms = 3000;  // td: holding the sensor this long opens the menu
};

struct GestureDecision {
    bool decided = false;         // a window closed (kind may still be kNone)
    GestureKind kind = GestureKind::kNone;
    uint8_t confidence = 0;       // 0-100
    float scores[kGestureCount] = {};  // per gesture, 1.0 = exactly at threshold
    uint8_t taps = 0;
    uint8_t reversals = 0;        // sustained back-and-forth swings
    // What the window measured, for tuning on real hardware (gdbg).
    uint16_t window_ms = 0;
    uint16_t strong_ms = 0;       // time the jolt stayed above half its peak
    uint8_t touch_pct = 0;
    uint8_t soft_reversals = 0;   // all swings, ringing included
    bool touched = false;
    bool rested_before = false;   // was resting when the window opened
    bool held_after = false;      // was held (not resting) afterwards
    float peak_gyro = 0.0f, peak_z = 0.0f, peak_xy = 0.0f, peak_tilt = 0.0f, yaw = 0.0f;
    float lift_cm = 0.0f;         // highest rise above where it rested
    float push = 0.0f;            // sideways push, low-passed (g)
    float peak_lin = 0.0f;        // biggest jolt, gravity removed (g)
    float decay = 0.0f;           // jolt left 150 ms after the peak, share of the peak
};

class GestureClassifier {
  public:
    static constexpr uint32_t kMinWindowMs = 250;
    static constexpr uint32_t kMaxWindowMs = 1200;
    static constexpr uint32_t kQuietMs = 150;
    static constexpr uint32_t kTapGapMs = 350;   // wait this long for the next tap
    static constexpr uint32_t kTapMaxMs = 600;   // longer presses are holds, not taps
    static constexpr uint32_t kKnockMs = 80;     // a knock's jolt is over within this
    // After a possible pickup, how long to watch whether Pipo is held.
    static constexpr uint32_t kConfirmMs = 500;
    // With the sensor held, decide this long before the menu hold fires.
    static constexpr uint32_t kMenuMarginMs = 250;
    static constexpr float kLiftCm = 3.0f;       // rise that, held afterwards, makes a pickup
    static constexpr uint32_t kFlipMs = 2500;    // longest a flip may take

    // Feeds one sample. `imu` may be null (no IMU: only taps are seen).
    // `armed` false keeps the tracking going without opening a window,
    // e.g. while a reaction plays. Returns a decision when a window closes.
    GestureDecision update(uint32_t now_ms, const ImuSample* imu, bool touch,
                           const GestureThresholds& t, bool armed = true);
    void reset();
    bool sampling() const { return sampling_ || confirming_; }

    // Instantaneous features of the last sample, for calibration.
    float last_gyro() const { return gyro_; }
    float last_vertical() const { return vert_ < 0 ? -vert_ : vert_; }
    // The sideways push a swipe is scored on, in swipe-threshold units.
    float last_horizontal() const;
    float last_tilt() const;  // deg from the resting pose
    bool resting() const { return resting_; }

  private:
    struct Reversals {
        int8_t sign = 0;
        uint8_t count = 0;
        uint32_t last_ms = 0, first_ms = 0;
        // Counts direction changes beyond +/-h that are at least min_gap
        // apart: a hand shakes at 2-8 Hz, a bouncy surface rings faster.
        void feed(float v, float h, uint32_t now_ms, uint32_t min_gap) {
            const int8_t s = v > h ? 1 : (v < -h ? -1 : 0);
            if (s == 0 || s == sign) return;
            if (sign != 0) {
                if (now_ms - last_ms < min_gap) return;
                if (count == 0) first_ms = last_ms;
                if (count < 255) ++count;
            }
            sign = s;
            last_ms = now_ms;
        }
        uint32_t span() const { return count > 0 ? last_ms - first_ms : 0; }
    };

    void track(const ImuSample& s, uint32_t now_ms, float dt);
    bool is_flipped(uint32_t now_ms) const;
    void open_window(uint32_t now_ms, bool touch);
    // support: 0 unknown, 1 held after the window, 2 resting after it.
    GestureDecision decide(const GestureThresholds& t, bool has_imu, int support) const;

    // --- Tracking, every sample ---
    bool have_baseline_ = false;
    uint32_t last_ms_ = 0;
    bool was_touch_ = false;
    uint32_t press_ms_ = 0;
    float up_[3] = {0.0f, 0.0f, 1.0f};   // gravity direction, sensor frame
    float g0_ = 1.0f;                    // |a| at rest, so scale errors cancel
    float rest_up_[3] = {0.0f, 0.0f, 1.0f};  // up while last resting
    float bias_[3] = {0.0f, 0.0f, 0.0f};     // gyro bias left after the boot calibration
    float motion_ = 0.0f;                // smoothed squared rotation rate (dps^2)
    uint32_t still_ms_ = 0;
    bool resting_ = false;
    uint32_t rest_end_ms_ = 0;           // when Pipo last stopped resting
    bool fresh_ = false;                 // off a rest recently, not picked up yet
    uint32_t upright_ms_ = 0;            // when Pipo was last the right way up
    float vel_ = 0.0f, height_ = 0.0f;  // vertical, m/s and m, since resting
    // Vertical acceleration of the last ~150 ms of rest: stillness is only
    // seen to end a little late, so a lift's first push is replayed from here.
    static constexpr int kHist = 32;
    float vert_hist_[kHist] = {};
    uint8_t hist_pos_ = 0;
    float lp_[5] = {};                   // shake band low-pass: lin x, y, gyro x, y, z
    float gyro_ = 0.0f, vert_ = 0.0f, horiz_ = 0.0f, lin_ = 0.0f;

    // --- Window ---
    bool sampling_ = false;
    bool confirming_ = false;
    uint32_t start_ms_ = 0, last_activity_ms_ = 0, end_ms_ = 0;
    float peak_gyro_ = 0.0f, peak_vert_ = 0.0f, peak_horiz_ = 0.0f, peak_push_ = 0.0f;
    float peak_lin_ = 0.0f, late_lin_ = 0.0f;
    uint32_t peak_ms_ = 0;
    uint32_t strong_ms_ = 0;
    float max_height_ = 0.0f, max_vel_ = 0.0f;
    float min_tilt_cos_ = 1.0f, end_tilt_cos_ = 1.0f;
    bool flipped_ = false;
    bool rested_before_ = false;
    bool jolted_ = false;
    bool struck_at_rest_ = false;
    uint16_t confirm_samples_ = 0, confirm_moving_ = 0;
    float yaw_deg_ = 0.0f;
    uint16_t samples_ = 0, touch_samples_ = 0;
    uint8_t taps_ = 0;
    bool touched_ = false;
    Reversals rev_[5];
    Reversals rev_any_[5];  // no spacing rule: ringing too, for gdbg
};

}  // namespace pipo
