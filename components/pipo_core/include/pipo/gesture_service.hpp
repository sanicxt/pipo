#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>

#include "pipo/display_backend.hpp"
#include "pipo/gesture_classifier.hpp"
#include "pipo/motion_gate.hpp"
#include "pipo/mpu6050_ahrs_ng.hpp"

namespace pipo {

enum class GestureEvent : uint8_t {
    kNone,
    kPat,
    kShake,
    kSwipe,
    kPickup,
};

enum class CalibrationPhase : uint8_t {
    kIdle,
    kWait,
    kCapturing,
    kComplete,
};

class GestureService {
  public:
    void start(bool dummy_enabled, int i2c_sda_pin = 10, int i2c_scl_pin = 7,
               DisplayBackend* display = nullptr,
               std::function<uint8_t(int)> touch_probe = nullptr);
    void restore(bool matching, uint32_t rt, uint32_t cf, uint32_t cd, const std::string& actions_csv);
    std::string poll(uint32_t now_ms, bool touch_active);
    void set_matching_enabled(bool enabled);
    bool matching_enabled() const { return matching_enabled_; }
    void set_suspended(bool suspended);
    // While suspended with gestures on: keep just enough of the IMU awake to
    // notice being picked up. poll_pickup() then turns true once.
    void set_doze(bool doze);
    bool poll_pickup();
    // "full", "accel" (gyro off until something moves), "doze", "off" or "none".
    const char* imu_power() const;
    bool suspended() const { return suspended_; }
    // True while a validated gesture's expression animation is playing
    // (kActive state). Shuffle must not override it during this window.
    bool reacting() const { return state_ == State::kActive; }
    void set_reaction_time(uint32_t value) { reaction_time_ms_ = std::clamp<uint32_t>(value, 100, 60000); }
    uint32_t reaction_time_ms() const { return reaction_time_ms_; }
    void set_confidence(uint32_t value) { confidence_percent_ = std::min<uint32_t>(value, 100); }
    uint32_t confidence_percent() const { return confidence_percent_; }
    void set_cooldown(uint32_t value) { cooldown_ms_ = std::min<uint32_t>(value, 60000); }
    uint32_t cooldown_ms() const { return cooldown_ms_; }

    // --- Threshold Tuning ---
    // Clamped here so neither a bad command nor a bad stored value sticks.
    void set_shake_threshold(float val) { shake_threshold_ = clamped(val, 20.0f, 2000.0f, shake_threshold_); }
    float shake_threshold() const { return shake_threshold_; }
    void set_pat_threshold(float val) { pat_threshold_ = clamped(val, 0.05f, 2.0f, pat_threshold_); }
    float pat_threshold() const { return pat_threshold_; }
    void set_swipe_threshold(float val) { swipe_threshold_ = clamped(val, 0.05f, 2.0f, swipe_threshold_); }
    float swipe_threshold() const { return swipe_threshold_; }
    void set_touch_threshold(float val) { touch_ratio_threshold_ = clamped(val, 0.0f, 1.0f, touch_ratio_threshold_); }
    float touch_threshold() const { return touch_ratio_threshold_; }
    void set_pickup_tilt_deg(float val) { pickup_tilt_deg_ = clamped(val, 5.0f, 90.0f, pickup_tilt_deg_); }
    float pickup_tilt_deg() const { return pickup_tilt_deg_; }
    void set_inverted(bool inv) { inverted_ = inv; }
    bool inverted() const { return inverted_; }
    void set_menu_hold_ms(uint32_t v) { menu_hold_ms_ = v; }
    void set_touch_min_taps(uint8_t v) { touch_min_taps_ = std::clamp<uint8_t>(v, 1, 5); }
    uint8_t touch_min_taps() const { return touch_min_taps_; }
    // ------------------------

    // --- Per-Gesture Calibration ---
    bool calibrating() const { return calib_.phase != CalibrationPhase::kIdle; }
    CalibrationPhase calibration_phase() const { return calib_.phase; }
    int calibration_gesture_index() const { return calib_.gesture_index; }
    float calibration_peak() const { return calib_.peak_value; }
    float calibration_new_threshold() const { return calib_.new_threshold; }
    uint32_t calibration_progress_ms() const { return calib_.capture_ms; }

    void start_calibration(int gesture_index, uint32_t now_ms);
    void abort_calibration();
    /// Returns non-empty JSON string when calibration completes or aborts
    std::string calibration_tick(uint32_t now_ms, bool touch_active);
    std::string calibration_status_json() const;
    // ---------------------------

    /// Name of the gesture recognised by the last poll() ("pat", "spin"…),
    /// cleared by reading it. Sent to the app as the gesture notification.
    std::string take_event() { return std::move(event_); }
    /// True once when a reaction's time is up, cleared by reading it.
    bool take_reaction_end() { return std::exchange(reaction_ended_, false); }
    // Debug: one "gdbg:" line per gesture window (what it measured and how
    // every gesture scored), sent over BLE so tuning works off the cable.
    void set_debug(bool on) { debug_ = on; }
    bool debug() const { return debug_; }
    std::string take_debug() { return std::move(debug_line_); }

    // False (and no change) for a bad index or an unstorable name.
    bool set_action(int index, const std::string& action);
    /// Actions of every gesture, comma separated in index order (NVS "ga").
    std::string actions_csv() const;
    std::string action(int index) const;
    std::string list_json() const;
    std::string settings_json() const;

    float pitch() const { return inverted_ ? -mpu_.data().pitch : mpu_.data().pitch; }
    float roll() const { return mpu_.data().roll; }
    bool mpu_available() const { return mpu_available_; }
    const char* imu_name() const { return mpu_available_ ? mpu_.chip_name() : "none"; }
    bool mpu_whoami_ok() const { return mpu_.whoami_read_ok(); }

  private:
    static float clamped(float v, float lo, float hi, float fallback) {
        return v != v ? fallback : std::clamp(v, lo, hi);  // v != v: NaN
    }
    bool init_mpu(int i2c_sda_pin, int i2c_scl_pin, DisplayBackend* display,
                  std::function<uint8_t(int)>& touch_probe);
    bool read_mpu_sample();
    bool read_imu_batch();
    static ImuSample to_sample(const ImuFrame& f);
    void log_decision(const GestureDecision& d);
    void draw_calibration(DisplayBackend* display, int percent, bool done);

    GestureClassifier classifier_{};
    GestureThresholds thresholds() const;
    void reset_classifier();

    enum class State { kReady, kActive, kCooldown };
    State state_ = State::kReady;
    uint32_t state_start_ms_ = 0;

    struct CalibrationState {
        CalibrationPhase phase = CalibrationPhase::kIdle;
        uint32_t phase_start_ms = 0;
        uint32_t calib_start_ms = 0;
        uint32_t capture_ms = 0;
        int gesture_index = -1;
        float peak_value = 0.0f;
        float new_threshold = 0.0f;
        float old_threshold = 0.0f;
        int sample_count = 0;
        uint8_t tap_count = 0;
        bool was_touch = false;
        uint32_t press_ms = 0;

        static constexpr uint32_t kWaitMs = 500;
        static constexpr uint32_t kCaptureMs = 3000;
        static constexpr uint32_t kTotalTimeoutMs = 15000;
        static constexpr float kThresholdRatio = 0.70f;

        void reset() {
            phase = CalibrationPhase::kIdle;
            phase_start_ms = 0;
            calib_start_ms = 0;
            capture_ms = 0;
            gesture_index = -1;
            peak_value = 0.0f;
            new_threshold = 0.0f;
            old_threshold = 0.0f;
            sample_count = 0;
            tap_count = 0;
            was_touch = false;
            press_ms = 0;
        }
    };
    CalibrationState calib_{};

    bool dummy_enabled_ = true;
    bool matching_enabled_ = true;
    bool suspended_ = false;
    bool dozing_ = false;
    MotionGate gate_{};
    bool inverted_ = false;
    uint32_t reaction_time_ms_ = 1500;
    uint32_t confidence_percent_ = 70;
    uint32_t cooldown_ms_ = 1500;

    float shake_threshold_ = 200.0f;
    float pat_threshold_ = 0.32f;
    float swipe_threshold_ = 0.45f;
    float touch_ratio_threshold_ = 0.05f;
    float pickup_tilt_deg_ = 30.0f;
    uint8_t touch_min_taps_ = 1;
    uint32_t menu_hold_ms_ = 3000;

    static constexpr int kLabelCount = kGestureCount;
    const char* labels_[kLabelCount] = {"pat",  "shake", "swipe", "pickup", "double", "knock",
                                        "spin", "flip",  "toss",  "rock",   "hug"};
    std::string actions_[kLabelCount] = {"happy",    "angry",  "curious", "awe",     "joy",  "surprised",
                                         "confused", "scared", "glee",    "serene",  "love"};
    std::string event_;
    bool reaction_ended_ = false;
    bool debug_ = false;
    std::string debug_line_;

    bool mpu_available_ = false;
    bool mpu_calibrated_ = false;
    static constexpr uint8_t kMpuFailLimit = 20;
    uint8_t mpu_fail_count_ = 0;
    int i2c_sda_pin_ = 10;
    int i2c_scl_pin_ = 7;
    uint32_t last_mpu_read_ms_ = 0;
    Mpu6050AhrsNg mpu_{};
};

}  // namespace pipo
