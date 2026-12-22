#pragma once

#include "pipo/face_raster.hpp"

#include <cmath>

namespace pipo {

// Pose of the face plane. Angles are in degrees.
//   yaw   > 0 : face turns toward the viewer's right (+x side recedes)
//   pitch > 0 : face tilts up (bottom comes toward the viewer)
//   roll  > 0 : clockwise lean on screen
//   z     > 0 : face moves toward the viewer (gets bigger)
struct HeadPose {
  float yaw = 0.0f;
  float pitch = 0.0f;
  float roll = 0.0f;
  float z = 0.0f;
  float tx = 0.0f;  // screen-space translation (px)
  float ty = 0.0f;
  float sx = 1.0f;  // squash/stretch, applied in face-local space
  float sy = 1.0f;
};

// Projects face-local points (origin = face centre, x right, y down,
// z toward viewer) to screen pixels. Trig runs once per setup(), so the
// per-vertex cost is a handful of multiplies and one divide.
class Projector {
 public:
  void setup(const HeadPose& p, float cx, float cy, float focal = 110.0f) {
    constexpr float kDeg = 3.14159265f / 180.0f;
    const float cyw = std::cos(p.yaw * kDeg), syw = std::sin(p.yaw * kDeg);
    const float cp = std::cos(p.pitch * kDeg), sp = std::sin(p.pitch * kDeg);
    const float cr = std::cos(p.roll * kDeg), sr = std::sin(p.roll * kDeg);
    // R = Rroll * Ryaw * Rpitch
    // Rpitch: y' = y*cp - z*sp ; z' = y*sp + z*cp
    // Ryaw:   x' = x*cyw + z*syw ; z' = -x*syw + z*cyw
    // Rroll:  x' = x*cr - y*sr ; y' = x*sr + y*cr
    const float a00 = cyw, a01 = syw * sp, a02 = syw * cp;
    const float a10 = 0.0f, a11 = cp, a12 = -sp;
    const float a20 = -syw, a21 = cyw * sp, a22 = cyw * cp;
    m_[0] = cr * a00 - sr * a10;
    m_[1] = cr * a01 - sr * a11;
    m_[2] = cr * a02 - sr * a12;
    m_[3] = sr * a00 + cr * a10;
    m_[4] = sr * a01 + cr * a11;
    m_[5] = sr * a02 + cr * a12;
    m_[6] = a20;
    m_[7] = a21;
    m_[8] = a22;
    cx_ = cx + p.tx;
    cy_ = cy + p.ty;
    f_ = focal;
    tz_ = p.z;
    sx_ = p.sx;
    sy_ = p.sy;
  }

  Vec2 project(float x, float y, float z = 0.0f) const {
    x *= sx_;
    y *= sy_;
    const float rx = m_[0] * x + m_[1] * y + m_[2] * z;
    const float ry = m_[3] * x + m_[4] * y + m_[5] * z;
    // Perspective scale comes from the point on the face plane (z = 0).
    // Depth z (eye thickness) is then added at that same scale, so every
    // eye's side wall shifts the same way when the head turns. Full
    // perspective on z would pull back faces toward the screen centre,
    // which cancels the wall on one eye for left/right turns.
    float rz = m_[6] * x + m_[7] * y + tz_;
    if (rz > f_ * 0.8f) rz = f_ * 0.8f;  // never cross the camera
    const float s = f_ / (f_ - rz);
    return Vec2{cx_ + rx * s, cy_ + ry * s};
  }

  // Projects every point of a path in place (all at depth z).
  void project_path(Path& path, float z = 0.0f) const {
    for (int i = 0; i < path.n; ++i) {
      path.pts[i] = project(path.pts[i].x, path.pts[i].y, z);
    }
  }

  // Facing factor of the plane normal (1 = facing viewer, 0 = edge-on).
  float facing() const { return m_[8]; }

 private:
  float m_[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
  float cx_ = 64.0f, cy_ = 32.0f, f_ = 110.0f, tz_ = 0.0f;
  float sx_ = 1.0f, sy_ = 1.0f;
};

}  // namespace pipo
