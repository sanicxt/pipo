#pragma once

#include <cstdint>

namespace pipo {

// Hardware-free gesture classifier, so it can be exercised on the host
// (tools/gesture_sim). GestureService feeds it IMU samples and the touch
// state; it opens a window on the first sign of a gesture, collects
// features until the motion settles, then scores every gesture and picks one.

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
    float pitch = 0.0f, roll = 0.0f;        // deg
};

struct GestureThresholds {
    float shake_dps = 200.0f;    // gst: peak rotation rate of a shake
    float pat_g = 0.32f;         // gpt: vertical jolt of a pat
    float swipe_g = 0.45f;       // gvt: sideways jolt of a swipe
    float touch_ratio = 0.05f;   // gtt: share of the window the sensor must be touched
    float pickup_deg = 30.0f;    // gtd: tilt away from the resting pose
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
    uint8_t reversals = 0;
    // What the window measured, for tuning on real hardware (gdbg).
    uint16_t window_ms = 0;
    uint16_t strong_ms = 0;
    uint8_t touch_pct = 0;
    uint8_t soft_reversals = 0;
    bool touched = false;
    float peak_gyro = 0.0f, peak_z = 0.0f, peak_xy = 0.0f, peak_tilt = 0.0f, yaw = 0.0f;
};

class GestureClassifier {
  public:
    static constexpr uint32_t kMinWindowMs = 250;
    static constexpr uint32_t kMaxWindowMs = 1200;
    static constexpr uint32_t kQuietMs = 150;
    static constexpr uint32_t kTapGapMs = 350;   // wait this long for the next tap
    static constexpr uint32_t kTapMaxMs = 600;   // longer presses are holds, not taps
    static constexpr uint32_t kLiftMs = 100;     // sustained push that means "lifted"
    static constexpr float kSpinDeg = 90.0f;     // turn that makes a spin
    static constexpr uint32_t kKnockMs = 80;     // a knock's jolt is over within this
    static constexpr uint32_t kFreeFallMs = 60;  // weightless this long is a toss
    // With the sensor held, decide this long before the menu hold fires.
    static constexpr uint32_t kMenuMarginMs = 250;

    // Feeds one sample. `imu` may be null (no IMU: only taps are seen).
    // `armed` false keeps the baselines tracking without opening a window,
    // e.g. while a reaction plays. Returns a decision when a window closes.
    GestureDecision update(uint32_t now_ms, const ImuSample* imu, bool touch,
                           const GestureThresholds& t, bool armed = true);
    void reset();
    bool sampling() const { return sampling_; }

    // Instantaneous features of the last sample, for calibration.
    float last_gyro() const { return gyro_; }
    float last_vertical() const { return lin_z_; }
    float last_horizontal() const { return lin_xy_; }

  private:
    struct Reversals {
        int8_t sign = 0;
        uint8_t count = 0;
        void feed(float v, float h) {
            const int8_t s = v > h ? 1 : (v < -h ? -1 : 0);
            if (s == 0) return;
            if (sign != 0 && s != sign) ++count;
            sign = s;
        }
    };

    void open_window(uint32_t now_ms, bool touch);
    GestureDecision decide(const GestureThresholds& t, bool has_imu) const;

    bool have_baseline_ = false;
    float grav_[3] = {0.0f, 0.0f, 1.0f};  // fast gravity estimate, high-passes the jolts
    float rest_tilt_ = 0.0f;  // slow average of the tilt while idle
    uint32_t last_ms_ = 0;
    bool was_touch_ = false;
    uint32_t press_ms_ = 0;
    uint32_t drop_run_ms_ = 0, last_drop_ms_ = 0;
    uint32_t free_fall_run_ms_ = 0;

    float gyro_ = 0.0f, lin_z_ = 0.0f, lin_xy_ = 0.0f;

    // Window
    bool sampling_ = false;
    uint32_t start_ms_ = 0, last_activity_ms_ = 0;
    float ref_tilt_ = 0.0f;
    float peak_gyro_ = 0.0f, peak_z_ = 0.0f, peak_xy_ = 0.0f, peak_tilt_ = 0.0f;
    uint32_t lift_run_ms_ = 0, lift_ms_ = 0;
    uint32_t strong_ms_ = 0;  // time spent above half the pat threshold
    bool dropped_first_ = false;
    bool free_fall_ = false;
    bool started_upside_down_ = false;
    float yaw_deg_ = 0.0f;   // rotation about the vertical axis, integrated
    uint16_t samples_ = 0, touch_samples_ = 0;
    uint8_t taps_ = 0;
    bool touched_ = false;
    Reversals rev_g_[3], rev_a_[2];
    Reversals rev_soft_[3];  // gentle turns, for rocking
};

}  // namespace pipo
