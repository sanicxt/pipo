#pragma once

#include <cstdint>

namespace pipo {

// Decides when the gyro may be off. It draws most of the IMU's current
// (MPU-6500: 3.4 mA with it, 0.45 mA without), and a Pipo sitting on a desk
// has nothing for it to measure. The accelerometer keeps sampling at full
// speed meanwhile, so the 10-20 ms jolt of a knock still gets through, and
// any motion brings the gyro back.
// Hardware-free: tools/gesture_sim runs the same code.
class MotionGate {
  public:
    explicit MotionGate(uint32_t quiet_ms = 4000) : quiet_ms_(quiet_ms) {}

    // Every accelerometer sample, in g.
    void sample(float ax, float ay, float az) {
        const float a[3] = {ax, ay, az};
        if (!primed_) {
            for (int i = 0; i < 3; ++i) rest_[i] = smooth_[i] = a[i];
            primed_ = true;
        }
        // With the gyro off the resting pose is held (following only slow
        // drift), so a gentle tilt adds up instead of being tracked away.
        const float k = gyro_on_ ? 0.016f : 0.00025f;
        float fast = 0.0f, slow = 0.0f;
        for (int i = 0; i < 3; ++i) {
            smooth_[i] += 0.11f * (a[i] - smooth_[i]);
            const float df = a[i] - rest_[i];
            const float ds = smooth_[i] - rest_[i];
            fast += df * df;
            slow += ds * ds;
            rest_[i] += k * df;
        }
        // About 6x the noise of one sample, and of the smoothed signal.
        if (fast > kJolt * kJolt || slow > kLean * kLean) moved_ = true;
    }

    // Once a frame, after its samples. `busy`: touched, or the classifier
    // sees anything but rest. Returns whether the gyro should be on.
    bool update(uint32_t now_ms, bool busy) {
        if (gyro_on_ ? busy : (busy || moved_)) {
            gyro_on_ = true;
            quiet_since_ms_ = now_ms;
        } else if (gyro_on_ && now_ms - quiet_since_ms_ >= quiet_ms_) {
            gyro_on_ = false;
        }
        moved_ = false;
        return gyro_on_;
    }

    // The gyro was switched on by other means (wake-up, calibration).
    void reset(uint32_t now_ms) {
        gyro_on_ = true;
        primed_ = moved_ = false;
        quiet_since_ms_ = now_ms;
    }

  private:
    static constexpr float kJolt = 0.035f;  // g
    static constexpr float kLean = 0.015f;  // g, about 1 degree

    uint32_t quiet_ms_;
    uint32_t quiet_since_ms_ = 0;
    bool gyro_on_ = true;
    bool primed_ = false;
    bool moved_ = false;
    float rest_[3] = {};
    float smooth_[3] = {};
};

}  // namespace pipo
