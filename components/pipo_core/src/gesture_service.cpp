#include "pipo/gesture_service.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace pipo {

void GestureService::start(bool dummy_enabled, int i2c_sda_pin, int i2c_scl_pin,
                           DisplayBackend* display,
                           std::function<uint8_t(int)> touch_probe) {
    dummy_enabled_ = dummy_enabled;
    i2c_sda_pin_ = i2c_sda_pin;
    i2c_scl_pin_ = i2c_scl_pin;

    if (!dummy_enabled_) {
        mpu_available_ = init_mpu(i2c_sda_pin_, i2c_scl_pin_, display, touch_probe);
        mpu_calibrated_ = mpu_available_;
    }
}

void GestureService::restore(bool matching, uint32_t rt, uint32_t cf, uint32_t cd, const std::string& actions_csv) {
    set_reaction_time(rt);
    set_confidence(cf);
    set_cooldown(cd);

    if (!actions_csv.empty()) {
        std::size_t start = 0;
        std::size_t end = actions_csv.find(',');
        int i = 0;
        while (i < kLabelCount) {
            if (end != std::string::npos) {
                set_action(i, actions_csv.substr(start, end - start));
                start = end + 1;
                end = actions_csv.find(',', start);
            } else {
                set_action(i, actions_csv.substr(start));
                break;
            }
            i++;
        }
    }
    
    // Set matching state last to handle MPU sleep/wake correctly
    set_matching_enabled(matching);
}

void GestureService::set_matching_enabled(bool enabled) {
    if (matching_enabled_ == enabled) return;
    
    matching_enabled_ = enabled;
    if (mpu_available_) {
        // Only wake if we are NOT suspended
        if (enabled && !suspended_) {
            ESP_LOGI("pipo_gest", "Gestures enabled: Waking MPU");
            mpu_.wake();
            gate_.reset(last_mpu_read_ms_);
        } else if (!enabled) {
            dozing_ = false;
            ESP_LOGI("pipo_gest", "Gestures disabled: Sleeping MPU");
            mpu_.sleep();
        }
    }
    if (!enabled) reset_classifier();
}

void GestureService::set_suspended(bool suspended) {
    if (suspended_ == suspended) return;
    suspended_ = suspended;
    dozing_ = false;

    if (mpu_available_) {
        // If we are suspending, always sleep
        if (suspended) {
            ESP_LOGI("pipo_gest", "System suspended: Sleeping MPU");
            mpu_.sleep();
        }
        // If we are resuming, only wake if user enabled gestures
        else if (matching_enabled_) {
            ESP_LOGI("pipo_gest", "System resumed: Waking MPU");
            mpu_.wake();
            gate_.reset(last_mpu_read_ms_);
        }
    }
    if (suspended) reset_classifier();
}

void GestureService::set_doze(bool doze) {
    if (doze == dozing_ || !suspended_ || !matching_enabled_ || !mpu_available_) return;
    dozing_ = doze;
    if (doze) mpu_.doze();
    else mpu_.sleep();
}

bool GestureService::poll_pickup() { return dozing_ && mpu_available_ && mpu_.doze_moved(); }

const char* GestureService::imu_power() const {
    if (!mpu_available_) return "none";
    if (calibrating()) return "full";
    if (dozing_) return "doze";
    if (suspended_ || !matching_enabled_) return "off";
    return mpu_.gyro_on() ? "full" : "accel";
}

GestureThresholds GestureService::thresholds() const {
    GestureThresholds t;
    t.shake_dps = std::max(shake_threshold_, 20.0f);
    t.pat_g = std::max(pat_threshold_, 0.05f);
    t.swipe_g = std::max(swipe_threshold_, 0.05f);
    t.touch_ratio = touch_ratio_threshold_;
    t.pickup_deg = std::max(pickup_tilt_deg_, 5.0f);
    t.min_taps = touch_min_taps_;
    t.confidence_pct = confidence_percent_;
    t.menu_hold_ms = menu_hold_ms_;
    return t;
}

void GestureService::reset_classifier() {
    classifier_.reset();
    // Cutting a reaction short still has to give the old face back.
    if (state_ == State::kActive) reaction_ended_ = true;
    state_ = State::kReady;
}

ImuSample GestureService::to_sample(const ImuFrame& f) {
    ImuSample s;
    s.ax = f.ax;
    s.ay = f.ay;
    s.az = f.az;
    s.gx = f.gx;
    s.gy = f.gy;
    s.gz = f.gz;
    s.pitch = f.pitch;
    s.roll = f.roll;
    return s;
}

bool GestureService::read_imu_batch() {
    if (!read_mpu_sample()) {
        // A dead/unpowered MPU drags the shared I2C bus and corrupts the
        // display, so stop polling it after consecutive failures.
        if (++mpu_fail_count_ >= kMpuFailLimit) {
            mpu_available_ = false;
            mpu_calibrated_ = false;
            ESP_LOGW("pipo_gest", "MPU unresponsive, degrading to touch-only mode");
        }
        return false;
    }
    mpu_fail_count_ = 0;
    return true;
}

void GestureService::log_decision(const GestureDecision& d) {
    if (!debug_) return;
    char buf[200];
    int len = std::snprintf(buf, sizeof(buf), "classify:");
    for (int i = 0; i < kLabelCount && len < static_cast<int>(sizeof(buf)) - 16; ++i) {
        if (d.scores[i] >= 0.3f) {
            len += std::snprintf(buf + len, sizeof(buf) - len, " %s=%.2f", labels_[i], (double)d.scores[i]);
        }
    }
    const char* winner = d.kind == GestureKind::kNone ? "none" : labels_[static_cast<int>(d.kind)];
    ESP_LOGI("pipo_gest", "%s taps=%u rev=%u conf=%u%% -> %s", buf, (unsigned)d.taps, (unsigned)d.reversals,
             (unsigned)d.confidence, winner);

    // Kept under 240 bytes so it fits one notification at the usual MTU.
    char line[240];
    int n = std::snprintf(line, sizeof(line),
                          "gdbg:%s c%u w%u g%.0f z%.2f xy%.2f p%.2f t%.0f y%.0f h%.1f%s%s tp%u%s st%u d%.2f r%u/%u k%u |",
                          winner, (unsigned)d.confidence, (unsigned)d.window_ms, (double)d.peak_gyro,
                          (double)d.peak_z, (double)d.peak_xy, (double)d.push, (double)d.peak_tilt,
                          (double)d.yaw, (double)d.lift_cm, d.rested_before ? "R" : "", d.held_after ? "H" : "",
                          (unsigned)d.touch_pct, d.touched ? "T" : "", (unsigned)d.strong_ms, (double)d.decay,
                          (unsigned)d.reversals, (unsigned)d.soft_reversals, (unsigned)d.taps);
    for (int i = 0; i < kLabelCount && n < static_cast<int>(sizeof(line)) - 14; ++i) {
        if (d.scores[i] >= 0.1f) {
            n += std::snprintf(line + n, sizeof(line) - n, " %.4s%.2f", labels_[i], (double)d.scores[i]);
        }
    }
    debug_line_ = line;
}

std::string GestureService::poll(uint32_t now_ms, bool touch_active) {
    if (calibrating()) return "";
    if (!matching_enabled_ || suspended_) {
        return "";
    }

    const GestureThresholds t = thresholds();
    GestureDecision d;
    if (mpu_available_ && mpu_calibrated_) {
        if (now_ms - last_mpu_read_ms_ < 20) {
            return "";
        }
        last_mpu_read_ms_ = now_ms;
        if (!mpu_.finish_wake()) return "";
        if (!read_imu_batch()) return "";
        // Every FIFO sample since the last frame, 5 ms apart and ending now.
        // The classifier keeps its baselines current during a reaction but
        // only opens a new window once Pipo is ready again.
        const int n = mpu_.batch_size();
        for (int i = 0; i < n; ++i) {
            const ImuSample s = to_sample(mpu_.batch(i));
            gate_.sample(s.ax, s.ay, s.az);
            const uint32_t at = now_ms - static_cast<uint32_t>((n - 1 - i) * Mpu6050AhrsNg::kSamplePeriodMs);
            const bool armed = state_ == State::kReady && !d.decided;
            const GestureDecision r = classifier_.update(at, &s, touch_active, t, armed);
            if (r.decided && !d.decided) d = r;
        }
        mpu_.set_gyro(gate_.update(now_ms, touch_active || classifier_.sampling() || !classifier_.resting()));
    } else {
        // Without a working IMU the classifier only sees the touch sensor,
        // so taps still make a pat.
        d = classifier_.update(now_ms, nullptr, touch_active, t, state_ == State::kReady);
    }

    switch (state_) {
        case State::kReady:
            if (!d.decided) break;
            log_decision(d);
            if (d.kind != GestureKind::kNone) {
                event_ = labels_[static_cast<int>(d.kind)];
                state_ = State::kActive;
                state_start_ms_ = now_ms;
                return actions_[static_cast<int>(d.kind)];
            }
            break;

        case State::kActive:
            // Hold the reaction for rt; the application then puts back the
            // face it replaced.
            if (now_ms - state_start_ms_ >= reaction_time_ms_) {
                state_ = State::kCooldown;
                state_start_ms_ = now_ms;
                reaction_ended_ = true;
            }
            break;

        case State::kCooldown:
            if (now_ms - state_start_ms_ >= cooldown_ms_) {
                state_ = State::kReady;
            }
            break;
    }
    return "";
}

// ==========================================================================
// Per-Gesture Calibration
// ==========================================================================

void GestureService::start_calibration(int gesture_index, uint32_t now_ms) {
    if (gesture_index < 0 || gesture_index >= 4) return;

    calib_.reset();
    calib_.gesture_index = gesture_index;
    calib_.phase = CalibrationPhase::kWait;
    calib_.phase_start_ms = now_ms;
    calib_.calib_start_ms = now_ms;
    const float current[4] = {pat_threshold_, shake_threshold_, swipe_threshold_, pickup_tilt_deg_};
    calib_.old_threshold = (gesture_index == 0 && !(mpu_available_ && mpu_calibrated_))
                               ? static_cast<float>(touch_min_taps_)
                               : current[gesture_index];
    reset_classifier();

    dozing_ = false;
    if (mpu_available_) mpu_.wake();
    gate_.reset(now_ms);
    ESP_LOGI("pipo_gest", "CAL: Starting calibration for gesture[%d] %s",
             gesture_index, labels_[gesture_index]);
}

void GestureService::abort_calibration() {
    calib_.reset();
    if (mpu_available_ && (!matching_enabled_ || suspended_)) mpu_.sleep();
    ESP_LOGI("pipo_gest", "CAL: Aborted");
}

std::string GestureService::calibration_tick(uint32_t now_ms, bool touch_active) {
    if (calib_.phase == CalibrationPhase::kIdle) return "";

    const uint32_t elapsed_total = now_ms - calib_.calib_start_ms;
    if (elapsed_total > CalibrationState::kTotalTimeoutMs) {
        ESP_LOGW("pipo_gest", "CAL: Timeout after %ums — aborting",
                 static_cast<unsigned>(elapsed_total));
        const std::string gesture = labels_[calib_.gesture_index];
        calib_.reset();
        if (mpu_available_ && (!matching_enabled_ || suspended_)) mpu_.sleep();
        return "{\"type\":\"cal\",\"phase\":\"timeout\",\"gesture\":\"" + gesture + "\"}";
    }

    // Touch-only calibration: no gyro present, only pat (index 0) is supported.
    // It times a few seconds of tapping and sets how many taps make a pat.
    if (!mpu_available_ || !mpu_calibrated_) {
        if (calib_.gesture_index != 0) {
            ESP_LOGW("pipo_gest", "CAL: gesture[%d] %s not supported without IMU",
                     calib_.gesture_index, labels_[calib_.gesture_index]);
            const std::string gesture = labels_[calib_.gesture_index];
            calib_.reset();
            return "{\"type\":\"cal\",\"phase\":\"timeout\",\"gesture\":\"" + gesture + "\"}";
        }

        const bool rising = !calib_.was_touch && touch_active;
        const bool falling = calib_.was_touch && !touch_active;
        calib_.was_touch = touch_active;
        if (rising) calib_.press_ms = now_ms;
        const bool tap = falling && now_ms - calib_.press_ms <= GestureClassifier::kTapMaxMs;

        switch (calib_.phase) {
            case CalibrationPhase::kWait:
                if (rising) {
                    calib_.phase = CalibrationPhase::kCapturing;
                    calib_.phase_start_ms = now_ms;
                    calib_.capture_ms = 0;
                    calib_.tap_count = 0;
                    calib_.peak_value = 0.0f;
                    ESP_LOGI("pipo_gest", "CAL: NOW CAPTURING — tap the device");
                }
                break;

            case CalibrationPhase::kCapturing: {
                if (tap && calib_.tap_count < 255) {
                    calib_.tap_count++;
                    calib_.peak_value = calib_.tap_count;
                }
                calib_.capture_ms = now_ms - calib_.phase_start_ms;

                if (calib_.capture_ms >= CalibrationState::kCaptureMs) {
                    // Taps that land in one classifier window at the user's
                    // pace, scaled like the IMU thresholds.
                    const float per_window = calib_.tap_count * 600.0f / CalibrationState::kCaptureMs;
                    set_touch_min_taps(static_cast<uint8_t>(std::clamp(
                        static_cast<int>(std::lround(per_window * CalibrationState::kThresholdRatio)), 1, 3)));
                    calib_.new_threshold = static_cast<float>(touch_min_taps_);
                    calib_.phase = CalibrationPhase::kComplete;
                    ESP_LOGI("pipo_gest", "CAL: COMPLETE — gesture[0] taps=%u new_min_taps=%u",
                             (unsigned)calib_.tap_count, (unsigned)touch_min_taps_);
                    return calibration_status_json();
                }
                break;
            }

            default:
                break;
        }
        return "";
    }

    if (now_ms - last_mpu_read_ms_ < 20) return "";
    last_mpu_read_ms_ = now_ms;
    if (!mpu_.finish_wake()) return "";
    if (!read_imu_batch()) return "";

    // Same features the classifier scores, peak over this frame's samples,
    // so the thresholds line up.
    const GestureThresholds th = thresholds();
    float vertical = 0.0f, gyro = 0.0f, horizontal = 0.0f, tilt = 0.0f;
    const int n = mpu_.batch_size();
    for (int i = 0; i < n; ++i) {
        const ImuSample smp = to_sample(mpu_.batch(i));
        const uint32_t at = now_ms - static_cast<uint32_t>((n - 1 - i) * Mpu6050AhrsNg::kSamplePeriodMs);
        classifier_.update(at, &smp, touch_active, th, false);
        vertical = std::max(vertical, classifier_.last_vertical());
        gyro = std::max(gyro, classifier_.last_gyro());
        horizontal = std::max(horizontal, classifier_.last_horizontal());
        // From the last resting pose, as the classifier measures it.
        tilt = std::max(tilt, classifier_.last_tilt());
    }

    switch (calib_.phase) {
        case CalibrationPhase::kWait: {
            if (now_ms - calib_.phase_start_ms >= CalibrationState::kWaitMs) {
                calib_.phase = CalibrationPhase::kCapturing;
                calib_.phase_start_ms = now_ms;
                calib_.capture_ms = 0;
                calib_.peak_value = 0.0f;
                ESP_LOGI("pipo_gest", "CAL: NOW CAPTURING — perform gesture %s",
                         labels_[calib_.gesture_index]);
            }
            break;
        }

        case CalibrationPhase::kCapturing: {
            calib_.sample_count++;
            calib_.capture_ms = now_ms - calib_.phase_start_ms;

            float feature = 0.0f;
            switch (calib_.gesture_index) {
                case 0: feature = vertical;   break;
                case 1: feature = gyro;       break;
                case 2: feature = horizontal; break;
                case 3: feature = tilt;       break;
            }
            if (feature > calib_.peak_value) calib_.peak_value = feature;

            ESP_LOGD("pipo_gest", "CAL: capture g=%d f=%.3f peak=%.3f ms=%lu",
                     calib_.gesture_index, (double)feature, (double)calib_.peak_value,
                     (unsigned long)calib_.capture_ms);

            if (calib_.capture_ms >= CalibrationState::kCaptureMs) {
                float new_thresh = calib_.peak_value * CalibrationState::kThresholdRatio;
                // A capture without the gesture would make every twitch
                // count; keep the threshold above the noise floor.
                static constexpr float kFloor[4] = {0.12f, 60.0f, 0.15f, 10.0f};
                new_thresh = std::max(new_thresh, kFloor[calib_.gesture_index]);
                calib_.new_threshold = new_thresh;
                switch (calib_.gesture_index) {
                    case 0: pat_threshold_ = new_thresh;   break;
                    case 1: shake_threshold_ = new_thresh; break;
                    case 2: swipe_threshold_ = new_thresh; break;
                    case 3: pickup_tilt_deg_ = new_thresh; break;
                }
                calib_.phase = CalibrationPhase::kComplete;
                ESP_LOGI("pipo_gest", "CAL: COMPLETE — gesture[%d] peak=%.3f new_threshold=%.3f",
                         calib_.gesture_index, (double)calib_.peak_value, (double)new_thresh);
                return calibration_status_json();
            }
            break;
        }

        default:
            break;
    }

    return "";
}

std::string GestureService::calibration_status_json() const {
    const char* gesture_name = (calib_.gesture_index >= 0 && calib_.gesture_index < 4)
                                   ? labels_[calib_.gesture_index] : "unknown";
    const char* phase_str = "idle";
    switch (calib_.phase) {
        case CalibrationPhase::kWait:      phase_str = "wait";      break;
        case CalibrationPhase::kCapturing: phase_str = "capturing"; break;
        case CalibrationPhase::kComplete:  phase_str = "complete";  break;
        default: break;
    }

    char buf[256];
    std::snprintf(buf, sizeof(buf),
                  "{\"type\":\"cal\",\"phase\":\"%s\",\"gesture\":\"%s\",\"peak\":%.2f,"
                  "\"new\":%.2f,\"old\":%.2f,\"ratio\":%.2f,\"capture_ms\":%u,\"samples\":%d}",
                  phase_str, gesture_name,
                  calib_.peak_value, calib_.new_threshold, calib_.old_threshold,
                  CalibrationState::kThresholdRatio,
                  static_cast<unsigned>(calib_.capture_ms), calib_.sample_count);
    return buf;
}

bool GestureService::init_mpu(int i2c_sda_pin, int i2c_scl_pin, DisplayBackend* display,
                              std::function<uint8_t(int)>& touch_probe) {
    if (!mpu_.begin(i2c_sda_pin, i2c_scl_pin, 400000, I2C_NUM_0)) {
        return false;
    }

    int guard = 0;
    int last_drawn_pct = -1;
    // Room for a few motion restarts inside the calibration itself.
    while (!mpu_.is_calibrated() && guard < 12000) {
        mpu_.update();
        const int pct = (static_cast<int>(mpu_.calibration_progress()) * 100) / Mpu6050AhrsNg::kCalSamples;
        if (display != nullptr) {
            if (last_drawn_pct < 0 || pct >= last_drawn_pct + 4 || pct == 100) {
                draw_calibration(display, pct, false);
                last_drawn_pct = pct;
            }
        }
        if (touch_probe) {
            touch_probe(pct);
        }
        // Spacing the reads out averages over ~0.6 s of real data (the sensor
        // makes a new sample every 5 ms) instead of re-reading one sample.
        esp_rom_delay_us(1000);
        ++guard;
    }

    if (!mpu_.is_calibrated()) {
        ESP_LOGE("pipo_gest", "MPU calibration timed out! check I2C / sensor orientation");
        return false;
    }

    if (display != nullptr) {
        draw_calibration(display, 100, true);
        vTaskDelay(pdMS_TO_TICKS(250));
        display->clear();
        display->send_buffer();
    }

    return true;
}

bool GestureService::read_mpu_sample() {
    if (!mpu_.update()) {
        return false;
    }
    return true;
}

void GestureService::draw_calibration(DisplayBackend* display, int percent, bool done) {
    if (display == nullptr) {
        return;
    }
    display->clear();
    display->set_font_small();
    if (done) {
        display->draw_text(18, 30, "Calibration Done!");
    } else {
        display->draw_text(18, 22, "Calibrating IMU");
        display->draw_frame(14, 35, 100, 6);
        const int fill = (96 * std::max(0, std::min(100, percent))) / 100;
        display->fill_box(16, 37, fill, 2);
    }
    display->send_buffer();
}

bool GestureService::set_action(int index, const std::string& action) {
    if (index < 0 || index >= kLabelCount || action.size() > 24) return false;
    // Actions are stored comma separated and sent inside JSON.
    for (const char c : action) {
        if (static_cast<unsigned char>(c) < 0x20 || c == ',' || c == '"' || c == '\\') return false;
    }
    actions_[index] = action;
    return true;
}

std::string GestureService::action(int index) const {
    return (index >= 0 && index < kLabelCount) ? actions_[index] : std::string();
}

std::string GestureService::list_json() const {
    std::string out = "[";
    for (int i = 0; i < kLabelCount; ++i) {
        if (i > 0) out += ',';
        out += "{\"n\":\"";
        out += labels_[i];
        out += "\",\"a\":\"";
        out += actions_[i];
        out += "\"}";
    }
    out += ']';
    return out;
}

std::string GestureService::actions_csv() const {
    std::string out;
    for (int i = 0; i < kLabelCount; ++i) {
        if (i > 0) out += ',';
        out += actions_[i];
    }
    return out;
}

std::string GestureService::settings_json() const {
    char buf[1536];
    std::snprintf(buf, sizeof(buf),
                  "{\"gm\":%d,\"gi\":%d,\"rt\":%u,\"cf\":%u,\"cd\":%u,\"gst\":%.1f,\"gpt\":%.2f,\"gvt\":%.2f,\"gtt\":%.2f,\"gtd\":%.1f,\"map\":%s}",
                  matching_enabled_ ? 1 : 0,
                  inverted_ ? 1 : 0,
                  static_cast<unsigned>(reaction_time_ms_),
                  static_cast<unsigned>(confidence_percent_),
                  static_cast<unsigned>(cooldown_ms_),
                  shake_threshold_,
                  pat_threshold_,
                  swipe_threshold_,
                  touch_ratio_threshold_,
                  pickup_tilt_deg_,
                  list_json().c_str());
    return buf;
}

}  // namespace pipo
