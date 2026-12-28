// The sensor and firmware side of the gesture simulator: what the MPU-6050
// makes of the motion (bias, scale error, noise, its ~94 Hz low-pass, 16-bit
// samples clipped at +/-2 g and +/-250 dps, a 200 Hz FIFO), the driver's
// mount rotation and Mahony filter (shared with the firmware), the touch
// module's latency, and GestureService's frame loop and reaction cooldown
// around the real GestureClassifier.

#pragma once

#include <cmath>
#include <cstdint>
#include <random>
#include <vector>

#include "pipo/gesture_classifier.hpp"
#include "pipo/mahony_filter.hpp"
#include "pipo/motion_gate.hpp"
#include "sim_world.hpp"

namespace sim {

struct SensorParams {
    V3 accel_bias;               // g
    V3 accel_scale{1, 1, 1};
    V3 gyro_bias;                // deg/s, left over after the boot calibration
    double accel_noise = 0.006;  // g rms per sample
    double gyro_noise = 0.1;     // deg/s rms per sample
    double dlpf_hz = 146;        // each of two poles; ~94 Hz together (DLPF_CFG 2)
};

class Imu {
  public:
    SensorParams p;

    // Firmware: the pose at calibration reads as level.
    void calibrate_mount(V3 rest_g) {
        const double n = norm(rest_g);
        const double ux = rest_g.x / n, uy = rest_g.y / n, c = rest_g.z / n;
        const double k = 1.0 / (1.0 + c);
        const double m[9] = {1 - ux * ux * k, -ux * uy * k, -ux, -ux * uy * k, 1 - uy * uy * k, -uy, ux, uy,
                             1 - (ux * ux + uy * uy) * k};
        for (int i = 0; i < 9; ++i) mount_[i] = static_cast<float>(m[i]);
    }

    // Runs at the physics rate: the sensor's analogue front end.
    void feed(double dt, V3 accel_g, V3 gyro_dps) {
        const double a = 1 - std::exp(-2 * kPi * p.dlpf_hz * dt);
        auto lp = [a](double* s, double x) {
            s[0] += a * (x - s[0]);
            s[1] += a * (s[0] - s[1]);
            return s[1];
        };
        const double in[6] = {accel_g.x, accel_g.y, accel_g.z, gyro_dps.x, gyro_dps.y, gyro_dps.z};
        for (int i = 0; i < 6; ++i) out_[i] = lp(lpf_[i], in[i]);
    }

    void prime(V3 accel_g) {
        const double in[3] = {accel_g.x, accel_g.y, accel_g.z};
        for (int i = 0; i < 3; ++i) lpf_[i][0] = lpf_[i][1] = out_[i] = in[i];
    }

    // One FIFO sample through the driver (process_sample).
    pipo::ImuSample sample(std::mt19937& rng) {
        std::normal_distribution<double> na(0, p.accel_noise), ng(0, p.gyro_noise);
        auto clip16 = [](double v) {
            return static_cast<int16_t>(std::max(-32768.0, std::min(32767.0, std::round(v))));
        };
        const double bias_a[3] = {p.accel_bias.x, p.accel_bias.y, p.accel_bias.z};
        const double scale_a[3] = {p.accel_scale.x, p.accel_scale.y, p.accel_scale.z};
        const double bias_g[3] = {p.gyro_bias.x, p.gyro_bias.y, p.gyro_bias.z};
        int16_t raw[6];
        for (int i = 0; i < 3; ++i) raw[i] = clip16((out_[i] * scale_a[i] + bias_a[i] + na(rng)) * 16384.0);
        for (int i = 0; i < 3; ++i) raw[3 + i] = clip16((out_[3 + i] + bias_g[i] + ng(rng)) * 131.072);

        const float* m = mount_;
        const float sa[3] = {static_cast<float>(raw[0]), static_cast<float>(raw[1]), static_cast<float>(raw[2])};
        const float sg[3] = {static_cast<float>(raw[3]), static_cast<float>(raw[4]), static_cast<float>(raw[5])};
        float a[3], g[3];
        for (int r = 0; r < 3; ++r) {
            a[r] = m[r * 3] * sa[0] + m[r * 3 + 1] * sa[1] + m[r * 3 + 2] * sa[2];
            g[r] = m[r * 3] * sg[0] + m[r * 3 + 1] * sg[1] + m[r * 3 + 2] * sg[2];
        }
        constexpr float kGscale = (250.0f / 32768.0f) * (3.14159265358979323846f / 180.0f);
        ahrs.update(a[0], a[1], a[2], g[0] * kGscale, g[1] * kGscale, g[2] * kGscale, 0.005f);
        pipo::ImuSample s;
        s.ax = a[0] / 16384.0f;
        s.ay = a[1] / 16384.0f;
        s.az = a[2] / 16384.0f;
        s.gx = g[0] * 250.0f / 32768.0f;
        s.gy = g[1] * 250.0f / 32768.0f;
        s.gz = g[2] * 250.0f / 32768.0f;
        return s;
    }

    pipo::MahonyFilter ahrs;

  private:
    double lpf_[6][2] = {};
    double out_[6] = {};
    float mount_[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
};

// TTP223-style touch module: the output follows the pad after a delay.
struct TouchSensor {
    double on_delay = 0.03, off_delay = 0.03;
    bool out = false;
    double since = 0;
    bool update(bool raw, double dt) {
        if (raw == out) {
            since = 0;
        } else {
            since += dt;
            if (since >= (raw ? on_delay : off_delay)) {
                out = raw;
                since = 0;
            }
        }
        return out;
    }
};

struct Recognised {
    double t;  // s, scenario time
    pipo::GestureKind kind;
    pipo::GestureDecision d;
};

// GestureService::poll: reads the FIFO once a frame (at least 20 ms apart),
// back-dates the samples 5 ms apart, feeds them to the classifier with the
// frame's touch level, and holds off new windows while a reaction shows and
// during the cooldown.
class Firmware {
  public:
    pipo::GestureThresholds thresholds;
    uint32_t reaction_ms = 1500, cooldown_ms = 1500;
    bool has_imu = true;
    bool gate = true;  // gyro off while nothing moves
    std::vector<Recognised> windows;  // every closed window, recognised or not
    std::vector<Recognised> recognised;

    void push_sample(const pipo::ImuSample& s) { fifo_.push_back(s); }
    void set_euler(float roll, float pitch) { roll_ = roll; pitch_ = pitch; }

    // Returns the classifier's decision if a window closed this frame.
    void frame(uint32_t now_ms, bool touch, double scenario_t) {
        if (has_imu && now_ms - last_read_ms_ < 20) return;
        last_read_ms_ = now_ms;
        pipo::GestureDecision d;
        const bool ready = state_ == 0;
        if (has_imu) {
            const int n = static_cast<int>(std::min<size_t>(fifo_.size(), 32));
            const size_t first = fifo_.size() - n;  // an overflowed FIFO keeps the newest
            for (int i = 0; i < n; ++i) {
                pipo::ImuSample s = fifo_[first + i];
                // The driver: the last resting reading while the gyro is off
                // and for the 60 ms a 6050 needs to start it.
                float* g[3] = {&s.gx, &s.gy, &s.gz};
                const bool valid = gyro_on_ && now_ms >= gyro_ready_ms_;
                for (int k = 0; k < 3; ++k) {
                    if (valid) gyro_rest_[k] += 0.02f * (*g[k] - gyro_rest_[k]);
                    else *g[k] = gyro_rest_[k];
                }
                gate_.sample(s.ax, s.ay, s.az);
                s.roll = roll_;
                s.pitch = pitch_;
                const uint32_t at = now_ms - static_cast<uint32_t>((n - 1 - i) * 5);
                const auto r = classifier_.update(at, &s, touch, thresholds, ready && !d.decided);
                if (r.decided && !d.decided) d = r;
            }
            fifo_.clear();
            if (gate) {
                const bool on = gate_.update(now_ms, touch || classifier_.sampling() || !classifier_.resting());
                if (on && !gyro_on_) gyro_ready_ms_ = now_ms + 60;
                gyro_on_ = on;
            }
        } else {
            d = classifier_.update(now_ms, nullptr, touch, thresholds, ready);
        }
        if (d.decided) windows.push_back({scenario_t, d.kind, d});
        switch (state_) {
            case 0:
                if (d.decided && d.kind != pipo::GestureKind::kNone) {
                    recognised.push_back({scenario_t, d.kind, d});
                    state_ = 1;
                    state_ms_ = now_ms;
                }
                break;
            case 1:
                if (now_ms - state_ms_ >= reaction_ms) state_ = 2, state_ms_ = now_ms;
                break;
            default:
                if (now_ms - state_ms_ >= cooldown_ms) state_ = 0;
                break;
        }
    }
    bool sampling() const { return classifier_.sampling(); }
    bool gyro_on() const { return gyro_on_; }

  private:
    pipo::GestureClassifier classifier_;
    // Much shorter than on the device, so the gyro is off when a scenario
    // starts without simulating seconds of rest.
    pipo::MotionGate gate_{400};
    bool gyro_on_ = true;
    uint32_t gyro_ready_ms_ = 0;
    float gyro_rest_[3] = {};
    std::vector<pipo::ImuSample> fifo_;
    float roll_ = 0, pitch_ = 0;
    uint32_t last_read_ms_ = 0;
    int state_ = 0;
    uint32_t state_ms_ = 0;
};

}  // namespace sim
