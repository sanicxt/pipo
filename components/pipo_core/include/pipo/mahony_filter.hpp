#pragma once

#include <cmath>

namespace pipo {

// Mahony attitude filter. Hardware-free so the gesture simulator
// (tools/gesture_sim) runs exactly what the IMU driver runs.
//
// kp is high (30): tilt follows the accelerometer within ~35 ms, so the
// face reacts to tilting at once, but any linear acceleration (a push, a
// shake) shows up as tilt too. The gesture classifier keeps that in mind.
struct MahonyFilter {
    float q[4] = {1.0f, 0.0f, 0.0f, 0.0f};
    float kp = 30.0f;
    float ki = 0.0f;
    float ix = 0.0f, iy = 0.0f, iz = 0.0f;

    void reset() {
        q[0] = 1.0f;
        q[1] = q[2] = q[3] = 0.0f;
        ix = iy = iz = 0.0f;
    }

    // Accelerometer in any unit, gyro in rad/s, dt in s.
    void update(float ax, float ay, float az, float gx, float gy, float gz, float dt) {
        const float tmp = ax * ax + ay * ay + az * az;
        if (tmp > 0.0f) {
            const float recip_norm = 1.0f / std::sqrt(tmp);
            ax *= recip_norm;
            ay *= recip_norm;
            az *= recip_norm;

            const float vx = q[1] * q[3] - q[0] * q[2];
            const float vy = q[0] * q[1] + q[2] * q[3];
            const float vz = q[0] * q[0] - 0.5f + q[3] * q[3];

            const float ex = ay * vz - az * vy;
            const float ey = az * vx - ax * vz;
            const float ez = ax * vy - ay * vx;

            if (ki > 0.0f) {
                ix += ki * ex * dt;
                iy += ki * ey * dt;
                iz += ki * ez * dt;
                gx += ix;
                gy += iy;
                gz += iz;
            }

            gx += kp * ex;
            gy += kp * ey;
            gz += kp * ez;
        }

        dt *= 0.5f;
        gx *= dt;
        gy *= dt;
        gz *= dt;
        const float qa = q[0], qb = q[1], qc = q[2];

        q[0] += (-qb * gx - qc * gy - q[3] * gz);
        q[1] += (qa * gx + qc * gz - q[3] * gy);
        q[2] += (qa * gy - qb * gz + q[3] * gx);
        q[3] += (qa * gz + qb * gy - qc * gx);

        const float recip_norm = 1.0f / std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
        q[0] *= recip_norm;
        q[1] *= recip_norm;
        q[2] *= recip_norm;
        q[3] *= recip_norm;
    }

    // Degrees.
    void euler(float* roll, float* pitch, float* yaw) const {
        constexpr float kToDeg = 180.0f / 3.14159265358979323846f;
        *roll = std::atan2((q[0] * q[1] + q[2] * q[3]), 0.5f - (q[1] * q[1] + q[2] * q[2])) * kToDeg;
        *pitch = std::asin(2.0f * (q[0] * q[2] - q[1] * q[3])) * kToDeg;
        *yaw = -std::atan2((q[1] * q[2] + q[0] * q[3]), 0.5f - (q[2] * q[2] + q[3] * q[3])) * kToDeg;
    }
};

}  // namespace pipo
