// Physical model of Pipo for the gesture simulator: a rigid box on four
// rubber feet, resting on a surface that has its own vibration mode (a desk
// top that rings when knocked, a mattress that sways), pushed around by a
// hand (a compliant grasp), a fingertip (a soft contact on the head, which is
// also what the touch sensor feels) and a knuckle (a short force pulse).
//
// Units: metres, seconds, newtons, radians. World z is up; body z is up when
// Pipo sits level, x to its right, y towards the viewer.

#pragma once

#include <algorithm>
#include <cmath>

namespace sim {

constexpr double kPi = 3.14159265358979323846;
constexpr double kG = 9.80665;

struct V3 {
    double x = 0, y = 0, z = 0;
};
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator*(V3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
inline V3 operator*(double s, V3 a) { return a * s; }
inline V3& operator+=(V3& a, V3 b) { return a = a + b; }
inline double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline double norm(V3 a) { return std::sqrt(dot(a, a)); }

struct Q {
    double w = 1, x = 0, y = 0, z = 0;
};
inline Q operator*(Q a, Q b) {
    return {a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z, a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x, a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w};
}
inline Q conj(Q a) { return {a.w, -a.x, -a.y, -a.z}; }
inline Q normalized(Q a) {
    const double n = std::sqrt(a.w * a.w + a.x * a.x + a.y * a.y + a.z * a.z);
    return {a.w / n, a.x / n, a.y / n, a.z / n};
}
inline V3 rotate(Q q, V3 v) {
    const Q r = q * Q{0, v.x, v.y, v.z} * conj(q);
    return {r.x, r.y, r.z};
}
inline Q axis_angle(V3 axis, double angle) {
    const double n = norm(axis);
    if (n < 1e-12 || angle == 0) return {};
    const double s = std::sin(angle / 2) / n;
    return {std::cos(angle / 2), axis.x * s, axis.y * s, axis.z * s};
}
// Rotation vector (axis * angle) of q.
inline V3 rotvec(Q q) {
    if (q.w < 0) q = {-q.w, -q.x, -q.y, -q.z};
    const double s = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z);
    if (s < 1e-12) return {2 * q.x, 2 * q.y, 2 * q.z};
    const double angle = 2 * std::atan2(s, q.w);
    return V3{q.x, q.y, q.z} * (angle / s);
}

// What Pipo stands on. The top moves as a damped mass-spring (one vertical
// and one horizontal mode), so knocking the desk shakes Pipo through it.
struct SurfaceParams {
    const char* name = "desk";
    double k = 1e5;        // feet + surface stiffness, all four feet together (N/m)
    double zeta = 0.3;     // damping ratio of Pipo bouncing on it
    double mu = 0.4;       // friction
    double tilt = 0.0;     // rad
    double tilt_dir = 0.0; // rad, downhill direction
    double mode_hz = 40, mode_zeta = 0.05, mode_mass = 15;   // vertical mode of the top
    double lat_hz = 12, lat_zeta = 0.08, lat_mass = 30;      // horizontal mode
};

struct Body {
    double m = 0.05;
    V3 inertia{2e-5, 2e-5, 2e-5};  // principal, body frame
    double half_w = 0.02, half_d = 0.016;
    double base_z = -0.016;  // feet, relative to the centre of mass
    double top_z = 0.024;    // head, relative to the centre of mass
    V3 imu{0, 0, 0};         // sensor position, body frame

    V3 p, v;          // world
    Q q;              // body -> world
    V3 w;             // body rates, body frame
    // Last step's accelerations, for the sensor.
    V3 a_world;       // including gravity
    V3 alpha_body;
};

// Everything a scenario does in one step. Offsets are relative to where the
// hand or finger engaged (see World).
struct Input {
    bool hand = false;
    V3 hand_dp;      // world offset of the grasp target from the grasp origin
    Q hand_dq;       // world rotation applied to the orientation at the grasp
    bool hand_planar = false;  // sliding on the surface: pushes and turns in the plane, presses lightly
    bool finger = false;
    V3 finger_dp;    // fingertip offset from the head-top centre at engagement
    bool palm = false;  // a palm resting on the head (touch on, light press)
    V3 knock_force;  // world, applied at knock_point
    V3 knock_point;  // body frame
    V3 surface_force;  // world, applied to the surface's moving top
};

struct HandParams {
    double k = 1500, zeta = 0.6;       // grasp stiffness (N/m)
    double rot_hz = 30, rot_zeta = 0.6;
    double tremor_mm = 0.06, tremor_deg = 0.1, tremor_hz = 9.5;
};

struct FingerParams {
    double k = 1500, zeta = 0.5;  // fingertip pad
    double mu = 0.8;
};

class World {
  public:
    Body body;
    SurfaceParams surf;
    HandParams hand;
    FingerParams finger;
    bool has_surface = true;
    // Surface top motion.
    V3 top_p, top_v;
    // Results of the last step.
    bool touching = false;  // fingertip or palm on the head
    double finger_force = 0;

    void place_on_surface() {
        // Feet sunk by the static load, body tilted with the surface.
        body.q = axis_angle({std::sin(surf.tilt_dir), -std::cos(surf.tilt_dir), 0}, surf.tilt);
        const double sink = body.m * kG / surf.k;
        body.p = {0, 0, -body.base_z / std::cos(surf.tilt) - sink};
        body.v = body.w = {};
        top_p = top_v = {};
        surface_reaction_ = {0, 0, body.m * kG};
    }

    void place_in_air(double height) {
        body.q = {};
        body.p = {0, 0, height};
        body.v = body.w = {};
        top_p = top_v = {};
        surface_reaction_ = {0, 0, body.m * kG};
    }

    double surface_z(double x, double y) const {
        return top_p.z + std::tan(surf.tilt) * (x * std::cos(surf.tilt_dir) + y * std::sin(surf.tilt_dir));
    }

    void step(double t, double dt, const Input& in) {
        Body& b = body;
        const Q q = b.q;
        V3 force{0, 0, -b.m * kG};
        V3 torque_w;  // world frame
        const V3 w_world = rotate(q, b.w);
        // Friction is a steep damper near zero slip; explicit integration
        // only stays stable below this coefficient (N s/m), so cap it there.
        const double lever2 = b.half_w * b.half_w + b.top_z * b.top_z;
        const double c_max = 0.2 * std::min(b.m, std::min(b.inertia.x, b.inertia.z) / lever2) / dt;
        auto apply = [&](V3 f, V3 point_world) {
            force += f;
            torque_w += cross(point_world - b.p, f);
        };

        // Feet on the surface.
        if (has_surface) {
            const double kc = surf.k / 4;
            const double cc = 2 * surf.zeta * std::sqrt(surf.k * b.m) / 4;
            const double fx[4] = {1, -1, 1, -1}, fy[4] = {1, 1, -1, -1};
            for (int i = 0; i < 4; ++i) {
                const V3 rb{fx[i] * b.half_w * 0.9, fy[i] * b.half_d * 0.9, b.base_z};
                const V3 rw = rotate(q, rb);
                const V3 pc = b.p + rw;
                const V3 vc = b.v + cross(w_world, rw);
                const double pen = surface_z(pc.x, pc.y) - pc.z;
                if (pen <= 0) continue;
                const V3 rel = vc - top_v;
                double fn = kc * pen - cc * rel.z;
                if (fn <= 0) continue;
                // Regularised Coulomb friction (stiction ~ creeping below 0.5 mm/s).
                const double vt = std::sqrt(rel.x * rel.x + rel.y * rel.y);
                const double ft = std::min(surf.mu * fn / std::sqrt(vt * vt + 1e-6), c_max / 4);
                const V3 f{-rel.x * ft, -rel.y * ft, fn};
                apply(f, pc);
                surface_reaction_ += f * -1.0;
            }
        }

        // Hand: a 6-DoF spring-damper to the target pose.
        bool hand_new = false;
        if (in.hand && !hand_on_) {
            // The hand closes on Pipo where it is: the scripted offset at
            // this moment maps to the current pose.
            hand_p0_ = b.p - in.hand_dp;
            hand_q0_ = conj(in.hand_dq) * q;
            hand_t0_ = t;
            hand_on_ = hand_new = true;
            hand_release_ = -1;
        } else if (!in.hand && hand_on_ && hand_release_ < 0) {
            hand_release_ = t;  // fingers open over ~150 ms
            release_dp_ = last_dp_;
            release_dq_ = last_dq_;
        }
        double release = 1.0;
        if (hand_on_ && hand_release_ >= 0) {
            release = 1.0 - (t - hand_release_) / 0.15;
            if (release <= 0) hand_on_ = false;
        }
        if (hand_on_) {
            const V3 dp = hand_release_ >= 0 ? release_dp_ : in.hand_dp;
            const Q dq = hand_release_ >= 0 ? release_dq_ : in.hand_dq;
            last_dp_ = dp;
            last_dq_ = dq;
            const double tr = hand.tremor_mm * 1e-3;
            const double wt = 2 * kPi * hand.tremor_hz * t;
            // Physiological tremor: ~8-12 Hz, a few mg up to ~0.02 g.
            const V3 tremor{tr * std::sin(wt + 0.3) + 0.2 * tr * std::sin(1.7 * wt + 1.1),
                            tr * std::sin(1.13 * wt + 2.0), tr * 0.7 * std::sin(0.91 * wt + 4.0)};
            const double tra = hand.tremor_deg * kPi / 180;
            const Q trq = axis_angle({std::sin(0.7 * wt), std::cos(1.1 * wt), 0.3}, tra * std::sin(1.05 * wt));
            const V3 tp = hand_p0_ + dp + tremor;
            const Q tq = normalized(trq * dq * hand_q0_);
            if (hand_new) {
                hand_prev_p_ = tp;
                hand_prev_q_ = tq;
            }
            const V3 tv = (tp - hand_prev_p_) * (1 / dt);
            const V3 tw = rotvec(tq * conj(hand_prev_q_)) * (1 / dt);
            hand_prev_p_ = tp;
            hand_prev_q_ = tq;
            const double c = 2 * hand.zeta * std::sqrt(hand.k * b.m);
            // A grip takes Pipo's weight as the fingers close (~150 ms),
            // without first sagging into it.
            const double grip = std::min(1.0, (t - hand_t0_) / 0.15) * release;
            V3 f = (tp - b.p) * hand.k + (tv - b.v) * c + V3{0, 0, b.m * kG};
            if (in.hand_planar || (hand_release_ >= 0 && planar_)) f.z = -0.3;
            force += f * grip;
            const double iav = (b.inertia.x + b.inertia.y + b.inertia.z) / 3;
            const double wr = 2 * kPi * hand.rot_hz;
            const double kr = iav * wr * wr;
            const double cr = 2 * hand.rot_zeta * std::sqrt(kr * iav);
            V3 tau = rotvec(tq * conj(q)) * kr + (tw - w_world) * cr;
            if (in.hand_planar || (hand_release_ >= 0 && planar_)) tau = {0, 0, tau.z};  // only turns it
            torque_w += tau * std::min(1.0, release);
            if (hand_release_ < 0) planar_ = in.hand_planar;
        }

        // Fingertip on the head.
        touching = in.palm;
        finger_force = 0;
        if (in.finger && !finger_on_) {
            finger_p0_ = b.p + rotate(q, {0, 0, b.top_z});
            finger_prev_ = finger_p0_ + in.finger_dp;
            finger_on_ = true;
        } else if (!in.finger) {
            finger_on_ = false;
        }
        if (finger_on_) {
            const V3 tip = finger_p0_ + in.finger_dp;
            const V3 tip_v = (tip - finger_prev_) * (1 / dt);
            finger_prev_ = tip;
            const V3 tb = rotate(conj(q), tip - b.p);
            const double pen = b.top_z - tb.z;
            if (pen > -0.0005) touching = true;  // capacitive: senses just before contact
            if (pen > 0 && pen < 0.012 && std::fabs(tb.x) < b.half_w && std::fabs(tb.y) < b.half_d) {
                const V3 contact_w = b.p + rotate(q, {tb.x, tb.y, b.top_z});
                const V3 rel_w = tip_v - (b.v + cross(w_world, contact_w - b.p));
                const V3 rel_b = rotate(conj(q), rel_w);
                const double c = 2 * finger.zeta * std::sqrt(finger.k * b.m);
                const double fn = std::max(0.0, finger.k * pen - c * rel_b.z);
                const double vt = std::sqrt(rel_b.x * rel_b.x + rel_b.y * rel_b.y);
                const double ft = std::min(finger.mu * fn / std::sqrt(vt * vt + 1e-6), c_max);
                const V3 fb{rel_b.x * ft, rel_b.y * ft, -fn};
                apply(rotate(q, fb), contact_w);
                finger_force = fn;
            }
        }
        if (in.palm) apply(rotate(q, {0, 0, -0.25}), b.p + rotate(q, {0, 0, b.top_z}));

        // Knuckle.
        if (norm(in.knock_force) > 0) apply(in.knock_force, b.p + rotate(q, in.knock_point));

        // Rigid body, semi-implicit Euler.
        b.a_world = force * (1 / b.m);
        b.v += b.a_world * dt;
        b.p += b.v * dt;
        const V3 tb = rotate(conj(q), torque_w);
        const V3 iw{b.inertia.x * b.w.x, b.inertia.y * b.w.y, b.inertia.z * b.w.z};
        const V3 gyro = cross(b.w, iw);
        b.alpha_body = {(tb.x - gyro.x) / b.inertia.x, (tb.y - gyro.y) / b.inertia.y, (tb.z - gyro.z) / b.inertia.z};
        b.w += b.alpha_body * dt;
        b.q = normalized(q * Q{1, b.w.x * dt / 2, b.w.y * dt / 2, b.w.z * dt / 2});

        // The surface top: its modes, pushed by the scenario (a fist on the
        // desk) and, a little, by Pipo itself.
        if (has_surface) {
            auto mode = [&](double& x, double& v, double f_ext, double hz, double zeta, double mass) {
                const double wn = 2 * kPi * hz;
                const double a = f_ext / mass - wn * wn * x - 2 * zeta * wn * v;
                v += a * dt;
                x += v * dt;
            };
            const V3 fs = in.surface_force + surface_reaction_;
            mode(top_p.z, top_v.z, fs.z, surf.mode_hz, surf.mode_zeta, surf.mode_mass);
            mode(top_p.x, top_v.x, fs.x, surf.lat_hz, surf.lat_zeta, surf.lat_mass);
            mode(top_p.y, top_v.y, fs.y, surf.lat_hz, surf.lat_zeta, surf.lat_mass);
            // Only the dynamic part: the static load is in the rest position.
            surface_reaction_ = {0, 0, b.m * kG};
        }
    }

    // Specific force at the sensor (what an accelerometer reads), in g, body frame.
    V3 accel_g() const {
        const Body& b = body;
        const V3 r = b.imu;
        const V3 a_b = rotate(conj(b.q), b.a_world + V3{0, 0, kG});
        const V3 extra = cross(b.alpha_body, r) + cross(b.w, cross(b.w, r));
        return (a_b + extra) * (1 / kG);
    }
    // Body rates in deg/s.
    V3 gyro_dps() const { return body.w * (180 / kPi); }

  private:
    bool hand_on_ = false;
    double hand_t0_ = 0, hand_release_ = -1;
    bool planar_ = false;
    V3 last_dp_, release_dp_;
    Q last_dq_, release_dq_;
    V3 hand_p0_, hand_prev_p_;
    Q hand_q0_, hand_prev_q_;
    bool finger_on_ = false;
    V3 finger_p0_, finger_prev_;
    V3 surface_reaction_{0, 0, 0};  // force Pipo puts on the top, minus its weight
};

}  // namespace sim
