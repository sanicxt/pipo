#pragma once

namespace pipo {

// Damped harmonic spring (semi-implicit Euler, sub-stepped for stability).
// omega = natural frequency in rad/s, zeta = damping ratio
// (zeta < 1 overshoots, zeta == 1 is critically damped).
struct Spring {
  float x = 0.0f;
  float v = 0.0f;

  void snap(float value) {
    x = value;
    v = 0.0f;
  }

  void step(float target, float omega, float zeta, float dt) {
    if (dt <= 0.0f) return;
    // Most springs sit still most of the time; soft-float maths is not free.
    const float off = target - x;
    if (off < 0.001f && off > -0.001f && v < 0.01f && v > -0.01f) {
      snap(target);
      return;
    }
    // Keep h*omega <= 0.5 so stiff springs stay stable at large dt.
    int n = static_cast<int>(dt * omega * 2.0f) + 1;
    if (n > 8) n = 8;
    const float h = dt / static_cast<float>(n);
    const float k = omega * omega;
    const float c = 2.0f * zeta * omega;
    for (int i = 0; i < n; ++i) {
      v += (k * (target - x) - c * v) * h;
      x += v * h;
    }
  }

  bool settled(float target, float eps = 0.01f) const {
    const float d = target - x;
    return d < eps && d > -eps && v < eps * 10.0f && v > -eps * 10.0f;
  }
};

}  // namespace pipo
