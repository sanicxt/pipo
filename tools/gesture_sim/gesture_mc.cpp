// Monte Carlo test of the gesture classifier on simulated physics.
//
// Every scenario (a gesture, or something a person does that is not one) is
// run many times with random people, bots and surfaces: how hard and fast
// the finger taps, how high Pipo is lifted, how bouncy the bed is, the
// sensor's bias and noise, the touch module's latency, the frame rate. Each
// run goes through the real classifier (components/pipo_core) the way the
// firmware feeds it. The report is a confusion matrix per surface.
//
//   gesture_mc                      full suite, exits 1 below the targets
//   gesture_mc -n 20 -o pat         20 runs of the scenarios matching "pat"
//   gesture_mc -v                   also print every miss with its scores
//   gesture_mc --gyro-always        without the gyro power saving
//   gesture_mc --trace pat desk 3 out.csv   dump run 3 of pat on the desk

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "sim_device.hpp"
#include "sim_world.hpp"

using pipo::GestureKind;
using namespace sim;

namespace {

const char* gname(GestureKind k) {
    switch (k) {
        case GestureKind::kPat: return "pat";
        case GestureKind::kShake: return "shake";
        case GestureKind::kSwipe: return "swipe";
        case GestureKind::kPickup: return "pickup";
        case GestureKind::kDoubleTap: return "double";
        case GestureKind::kKnock: return "knock";
        case GestureKind::kSpin: return "spin";
        case GestureKind::kFlip: return "flip";
        case GestureKind::kToss: return "toss";
        case GestureKind::kRock: return "rock";
        case GestureKind::kHug: return "hug";
        default: return "none";
    }
}

struct Rng {
    std::mt19937 g;
    explicit Rng(uint32_t seed) : g(seed) {}
    double u(double a, double b) { return std::uniform_real_distribution<double>(a, b)(g); }
    double n(double sd) { return std::normal_distribution<double>(0, sd)(g); }
    bool chance(double p) { return u(0, 1) < p; }
    double sign() { return chance(0.5) ? 1 : -1; }
    V3 horizontal_dir() {
        const double a = u(0, 2 * kPi);
        return {std::cos(a), std::sin(a), 0};
    }
};

double minjerk(double s) {
    s = std::max(0.0, std::min(1.0, s));
    return s * s * s * (10 - 15 * s + 6 * s * s);
}
double half_sine(double t, double start, double len) {
    if (t < start || t >= start + len) return 0;
    return std::sin(kPi * (t - start) / len);
}

enum class Start { kSurface, kHeld, kHeldAbove };

using Drive = std::function<void(double t, Input&)>;

struct Scenario {
    std::string name;
    Start start = Start::kSurface;
    std::vector<GestureKind> want;  // acceptable first outcomes; empty = any (not scored)
    double duration = 2.0;          // s of scripted action
    Drive drive;
};

// --- Building blocks -------------------------------------------------------

// Finger taps on the head: hover, press in by `depth`, hold, lift.
struct Tap {
    double start, depth, v_down, hold, v_up, hover = 0.004;
    double tip_z(double t) const {
        const double t_down = (hover + depth) / v_down;
        const double t_up = (hover + depth) / v_up;
        if (t < start) return hover;
        double s = t - start;
        if (s < t_down) return hover - v_down * s;
        s -= t_down;
        if (s < hold) return -depth;
        s -= hold;
        if (s < t_up) return -depth + v_up * s;
        return hover;
    }
    double end() const { return start + (hover + depth) / v_down + hold + (hover + depth) / v_up; }
};

Tap random_tap(Rng& r, double start) {
    Tap t;
    t.start = start;
    const bool firm = r.chance(0.5);
    t.depth = firm ? r.u(0.002, 0.005) : r.u(0.0006, 0.002);
    t.v_down = firm ? r.u(0.15, 0.5) : r.u(0.04, 0.15);
    t.hold = r.u(0.02, 0.15);
    t.v_up = r.u(0.05, 0.3);
    return t;
}

Drive taps_drive(Rng& r, int count) {
    std::vector<Tap> taps;
    double at = 0.05;
    for (int i = 0; i < count; ++i) {
        taps.push_back(random_tap(r, at));
        at = taps.back().end() + r.u(0.08, 0.2);
    }
    const double ox = r.u(-0.008, 0.008), oy = r.u(-0.006, 0.006);
    const double slant = r.u(-0.3, 0.3);  // the finger comes in at an angle
    const V3 sd = r.horizontal_dir();
    return [=](double t, Input& in) {
        if (t < 0) return;
        double z = taps.front().hover;
        for (const auto& tap : taps) {
            if (t >= tap.start && t < tap.end()) z = tap.tip_z(t);
        }
        if (t > taps.back().end() + 0.05) return;
        in.finger = true;
        const double descent = taps.front().hover - z;
        in.finger_dp = V3{ox, oy, z} + sd * (slant * descent);
    };
}

// Hand target that lifts by `height`, tilts and turns, over `len` s from `start`.
struct Lift {
    double start, len, height;
    V3 move;           // horizontal drift while lifting
    V3 tilt_axis;
    double tilt, yaw;  // rad
    void apply(double t, Input& in) const {
        const double s = minjerk((t - start) / len);
        in.hand_dp = in.hand_dp + V3{move.x * s, move.y * s, height * s};
        in.hand_dq = axis_angle(tilt_axis, tilt * s) * axis_angle({0, 0, 1}, yaw * s) * in.hand_dq;
    }
};

Lift random_lift(Rng& r, double start) {
    Lift l;
    l.start = start;
    l.len = r.u(0.3, 1.0);
    l.height = r.u(0.04, 0.25);
    l.move = r.horizontal_dir() * r.u(0, 0.05);
    l.tilt_axis = r.horizontal_dir();
    l.tilt = r.chance(0.6) ? r.u(5, 45) * kPi / 180 : 0;
    l.yaw = r.u(-30, 30) * kPi / 180;
    return l;
}

// Slow wandering of a holding hand from `from` on, starting at zero (the
// tremor itself is in World).
void wander(double t, double phase, Input& in, double from = -10) {
    if (t <= from) return;
    auto at = [phase](double s) {
        return V3{0.002 * std::sin(2.1 * s + phase), 0.0015 * std::sin(1.3 * s + 2 * phase),
                  0.002 * std::sin(1.7 * s + 3 * phase)};
    };
    in.hand_dp = in.hand_dp + at(t) - at(from);
}

// A shake: the hand moves back and forth along `dir` and/or twists.
struct Shake {
    double start, hz, cycles, amp;  // amp in m
    V3 dir;
    V3 twist_axis;
    double twist;  // rad amplitude
    double env(double t) const {
        const double len = cycles / hz;
        const double s = (t - start) / len;
        if (s <= 0 || s >= 1) return 0;
        // Fast fade in and out, like a real hand.
        return std::min(1.0, std::min(s, 1 - s) * 6);
    }
    void apply(double t, Input& in) const {
        const double e = env(t);
        if (e == 0) return;
        const double w = std::sin(2 * kPi * hz * (t - start));
        in.hand_dp = in.hand_dp + dir * (amp * e * w);
        in.hand_dq = axis_angle(twist_axis, twist * e * w) * in.hand_dq;
    }
    double end() const { return start + cycles / hz; }
};

Shake random_shake(Rng& r, double start, bool on_surface) {
    Shake s;
    s.start = start;
    s.hz = r.u(3.0, 6.5);
    s.cycles = r.u(2.5, 6);
    const int style = static_cast<int>(r.u(0, 3));
    s.dir = r.horizontal_dir();
    if (!on_surface && style == 1) s.dir = V3{s.dir.x * 0.4, s.dir.y * 0.4, 0.9};  // up and down
    s.amp = r.u(0.008, 0.03);
    s.twist_axis = on_surface ? V3{0, 0, 1} : (r.chance(0.5) ? V3{0, 0, 1} : r.horizontal_dir());
    s.twist = (style == 2 ? r.u(15, 45) : r.u(0, 12)) * kPi / 180;
    if (style == 2) s.amp *= 0.4;  // mostly a wrist twist
    return s;
}

// --- Scenarios ---------------------------------------------------------------

std::vector<std::function<Scenario(Rng&, const std::string& surface)>> library() {
    std::vector<std::function<Scenario(Rng&, const std::string&)>> lib;
    const auto want = [](std::initializer_list<GestureKind> k) { return std::vector<GestureKind>(k); };
    const GestureKind kNone = GestureKind::kNone;

    lib.push_back([=](Rng&, const std::string&) {
        return Scenario{"rest", Start::kSurface, want({kNone}), 4.0, [](double, Input&) {}};
    });
    lib.push_back([=](Rng& r, const std::string&) {
        return Scenario{"pat", Start::kSurface, want({GestureKind::kPat}), 1.0, taps_drive(r, 1)};
    });
    lib.push_back([=](Rng& r, const std::string&) {
        return Scenario{"double tap", Start::kSurface, want({GestureKind::kDoubleTap}), 1.2,
                        taps_drive(r, static_cast<int>(r.u(2, 3.999)))};
    });
    lib.push_back([=](Rng& r, const std::string&) {
        // Finger lands near one edge and drags across the head.
        const V3 dir = r.horizontal_dir();
        const double depth = r.u(0.0008, 0.003), speed = r.u(0.12, 0.5), dist = r.u(0.02, 0.04);
        const double land = 0.05 + 0.006 / 0.1;
        const V3 from = dir * -0.012 + V3{r.u(-0.004, 0.004), r.u(-0.004, 0.004), 0};
        return Scenario{"swipe", Start::kSurface, want({GestureKind::kSwipe}), 1.0, [=](double t, Input& in) {
                            if (t < 0.05) return;
                            in.finger = true;
                            double z, along = 0;
                            if (t < land) {
                                z = 0.004 - 0.1 * (t - 0.05) * (0.004 + depth) / 0.006;
                                z = std::max(z, -depth);
                            } else {
                                z = -depth;
                                along = std::min(dist, speed * (t - land));
                                if (along >= dist) z = -depth + 0.1 * (t - land - dist / speed);
                            }
                            if (z > 0.006) in.finger = false;
                            in.finger_dp = from + dir * along + V3{0, 0, z};
                        }};
    });
    lib.push_back([=](Rng& r, const std::string&) {
        // A knuckle on Pipo's side.
        const V3 dir = r.horizontal_dir();
        const double f = r.u(2, 9), len = r.u(0.002, 0.006);
        const V3 point{-dir.x * 0.02, -dir.y * 0.016, r.u(-0.01, 0.02)};
        const double f_down = r.u(0, 0.3);
        return Scenario{"knock on Pipo", Start::kSurface, want({GestureKind::kKnock}), 0.6, [=](double t, Input& in) {
                            const double h = half_sine(t, 0.05, len);
                            in.knock_force = (dir + V3{0, 0, -f_down}) * (f * h);
                            in.knock_point = point;
                        }};
    });
    lib.push_back([=](Rng& r, const std::string& surface) {
        // A fist or knuckle on the desk next to Pipo; on a bed, a pat on the
        // mattress.
        const bool bed = surface == "bed";
        const double f = bed ? r.u(10, 60) : r.u(40, 200), len = bed ? r.u(0.02, 0.06) : r.u(0.003, 0.008);
        const V3 lat = r.horizontal_dir() * r.u(0, 0.3);
        return Scenario{"knock the surface", Start::kSurface,
                        bed ? std::vector<GestureKind>{} : want({GestureKind::kKnock}), 0.6,
                        [=](double t, Input& in) { in.surface_force = (lat + V3{0, 0, -1}) * (f * half_sine(t, 0.05, len)); }};
    });
    lib.push_back([=](Rng& r, const std::string&) {
        const Lift l = random_lift(r, r.u(0.05, 0.25));
        const double ph = r.u(0, 6);
        return Scenario{"pickup", Start::kSurface, want({GestureKind::kPickup}), l.start + l.len + 1.5,
                        [=](double t, Input& in) {
                            if (t < 0) return;
                            in.hand = true;
                            l.apply(t, in);
                            wander(t, ph, in, l.start + l.len);
                        }};
    });
    lib.push_back([=](Rng& r, const std::string&) {
        // A palm on the head, then lifted together.
        const Lift l = random_lift(r, r.u(0.2, 0.5));
        const double palm_from = r.u(0.0, 0.15), ph = r.u(0, 6);
        return Scenario{"hug", Start::kSurface, want({GestureKind::kHug}), l.start + l.len + 1.2,
                        [=](double t, Input& in) {
                            if (t < 0) return;
                            in.palm = t >= palm_from;
                            if (t < l.start - 0.1) return;
                            in.hand = true;
                            l.apply(t, in);
                            wander(t, ph, in, l.start + l.len);
                        }};
    });
    lib.push_back([=](Rng& r, const std::string&) {
        const double start = r.u(0.05, 0.2), len = r.u(0.4, 1.2), h = r.u(0.03, 0.12);
        const V3 axis = r.horizontal_dir();
        const double ph = r.u(0, 6);
        return Scenario{"flip", Start::kSurface, want({GestureKind::kFlip}), start + len + 1.5,
                        [=](double t, Input& in) {
                            if (t < 0) return;
                            in.hand = true;
                            const double s = minjerk((t - start) / len);
                            in.hand_dp = {0, 0, h * minjerk((t - start) / (0.3 * len))};
                            in.hand_dq = axis_angle(axis, kPi * s);
                            wander(t, ph, in, start + len);
                        }};
    });
    lib.push_back([=](Rng& r, const std::string&) {
        // Grabbed and wiggled on the spot.
        const Shake s = random_shake(r, 0.15, true);
        return Scenario{"shake on the surface", Start::kSurface, want({GestureKind::kShake}), s.end() + 0.5,
                        [=](double t, Input& in) {
                            if (t < 0 || t > s.end() + 0.2) return;
                            in.hand = true;
                            in.hand_planar = true;
                            s.apply(t, in);
                        }};
    });
    lib.push_back([=](Rng& r, const std::string& surface) {
        // Slid and turned to face someone, never lifted.
        const V3 move = r.horizontal_dir() * r.u(0.02, 0.1);
        const double yaw = r.u(-60, 60) * kPi / 180, len = r.u(0.4, 1.0);
        // On a soft bed a shove can tip Pipo over, so only hard surfaces are scored.
        return Scenario{"reposition", Start::kSurface,
                        surface == "bed" ? std::vector<GestureKind>{} : want({kNone}), len + 1.0,
                        [=](double t, Input& in) {
                            if (t < 0 || t > len + 0.2) return;
                            in.hand = true;
                            in.hand_planar = true;
                            const double s = minjerk(t / len);
                            in.hand_dp = move * s;
                            in.hand_dq = axis_angle({0, 0, 1}, yaw * s);
                        }};
    });
    lib.push_back([=](Rng& r, const std::string& surface) {
        // Spun round on the spot (spin used to be a gesture of its own).
        const double yaw = (r.chance(0.5) ? 1 : -1) * r.u(90, 270) * kPi / 180, len = r.u(0.5, 1.2);
        return Scenario{"spun on the spot", Start::kSurface,
                        surface == "bed" ? std::vector<GestureKind>{} : want({kNone}), len + 1.0,
                        [=](double t, Input& in) {
                            if (t < 0 || t > len + 0.2) return;
                            in.hand = true;
                            in.hand_planar = true;
                            in.hand_dq = axis_angle({0, 0, 1}, yaw * minjerk(t / len));
                        }};
    });
    lib.push_back([=](Rng& r, const std::string& surface) {
        // Typing on the same desk.
        std::vector<double> at;
        for (double t = 0.1; t < 3.0; t += r.u(0.08, 0.3)) at.push_back(t);
        const double f = r.u(1, 4);
        return Scenario{"typing nearby", Start::kSurface,
                        surface == "bed" ? std::vector<GestureKind>{} : want({kNone}), 3.2,
                        [=](double t, Input& in) {
                            for (double a : at) in.surface_force.z -= f * half_sine(t, a, 0.008);
                        }};
    });
    lib.push_back([=](Rng& r, const std::string&) {
        const V3 dir = r.horizontal_dir();
        const double f = r.u(40, 200), len = r.u(0.03, 0.09);
        return Scenario{"desk bumped", Start::kSurface, {}, 1.0,
                        [=](double t, Input& in) { in.surface_force = dir * (f * half_sine(t, 0.05, len)); }};
    });
    lib.push_back([=](Rng& r, const std::string&) {
        // Petting: a finger resting on the head, stroking slowly.
        const V3 dir = r.horizontal_dir();
        const double len = r.u(0.6, 1.5), amp = r.u(0.004, 0.01), depth = r.u(0.0005, 0.0015);
        return Scenario{"stroke", Start::kSurface, {}, len + 0.6, [=](double t, Input& in) {
                            if (t < 0.05 || t > len + 0.15) return;
                            in.finger = true;
                            const double z = t < 0.1 ? 0.002 : (t > len + 0.1 ? 0.004 : -depth);
                            in.finger_dp = dir * (amp * std::sin(2 * kPi * 1.5 * t)) + V3{0, 0, z};
                        }};
    });

    // --- In the hand ---
    lib.push_back([=](Rng& r, const std::string&) {
        const double ph = r.u(0, 6);
        return Scenario{"held still", Start::kHeld, want({kNone}), 3.0, [=](double t, Input& in) {
                            in.hand = true;
                            wander(t, ph, in);
                        }};
    });
    lib.push_back([=](Rng& r, const std::string&) {
        const Shake s = random_shake(r, 0.1, false);
        const double ph = r.u(0, 6);
        return Scenario{"shake in the hand", Start::kHeld, want({GestureKind::kShake}), s.end() + 1.0,
                        [=](double t, Input& in) {
                            in.hand = true;
                            wander(t, ph, in);
                            s.apply(t, in);
                        }};
    });
    lib.push_back([=](Rng& r, const std::string&) {
        const double start = 0.1, len = r.u(0.4, 1.2);
        const V3 axis = r.horizontal_dir();
        const double ph = r.u(0, 6);
        return Scenario{"flip in the hand", Start::kHeld, want({GestureKind::kFlip}), start + len + 1.2,
                        [=](double t, Input& in) {
                            in.hand = true;
                            wander(t, ph, in);
                            in.hand_dq = axis_angle(axis, kPi * minjerk((t - start) / len));
                        }};
    });
    lib.push_back([=](Rng& r, const std::string&) {
        Drive taps = taps_drive(r, 1);
        const double ph = r.u(0, 6);
        return Scenario{"pat in the hand", Start::kHeld, want({GestureKind::kPat}), 1.0, [=](double t, Input& in) {
                            in.hand = true;
                            wander(t, ph, in);
                            taps(t, in);
                        }};
    });
    lib.push_back([=](Rng& r, const std::string&) {
        // Walking around carrying Pipo.
        const double hz = r.u(1.6, 2.3), amp = r.u(0.005, 0.015);
        const double ph = r.u(0, 6);
        return Scenario{"carried while walking", Start::kHeld, want({kNone}), 4.0, [=](double t, Input& in) {
                            in.hand = true;
                            wander(t, ph, in);
                            if (t < 0) return;
                            const double e = std::min(1.0, t / 0.5);
                            in.hand_dp = in.hand_dp + V3{0.5 * amp * e * std::sin(kPi * hz * t), 0,
                                                         amp * e * std::sin(2 * kPi * hz * t)};
                        }};
    });
    lib.push_back([=](Rng& r, const std::string&) {
        // Tilted towards the face to have a look.
        const V3 axis = r.horizontal_dir();
        const double ang = r.u(20, 60) * kPi / 180, len = r.u(0.4, 1.0);
        const double ph = r.u(0, 6);
        return Scenario{"turned to look at", Start::kHeld, {}, len + 1.5, [=](double t, Input& in) {
                            in.hand = true;
                            wander(t, ph, in);
                            in.hand_dq = axis_angle(axis, ang * minjerk(t / len));
                        }};
    });
    lib.push_back([=](Rng& r, const std::string&) {
        // Lowered onto the surface and let go.
        const double len = r.u(0.4, 1.2), release = r.u(0.1, 0.4);
        return Scenario{"set down", Start::kHeldAbove, want({kNone}), len + release + 1.5,
                        [=](double t, Input& in) {
                            if (t > len + release) return;
                            in.hand = true;
                            // Starts 8 cm up; ends 1 mm into the feet.
                            in.hand_dp = {0, 0, -0.081 * minjerk(t / len)};
                        }};
    });
    return lib;
}

// --- Running one trial ---------------------------------------------------------

SurfaceParams make_surface(const std::string& name, Rng& r) {
    SurfaceParams s;
    s.name = name == "desk" ? "desk" : (name == "mat" ? "mat" : "bed");
    if (name == "desk") {
        s.k = r.u(6e4, 2e5);
        s.zeta = r.u(0.15, 0.4);
        s.mu = r.u(0.3, 0.6);
        s.mode_hz = r.u(25, 60);
        s.mode_zeta = r.u(0.02, 0.08);
        s.mode_mass = r.u(8, 25);
        s.lat_hz = r.u(8, 20);
        s.lat_mass = r.u(15, 40);
        s.tilt = r.u(0, 2) * kPi / 180;
    } else if (name == "mat") {
        s.k = r.u(1e4, 3e4);
        s.zeta = r.u(0.3, 0.6);
        s.mu = r.u(0.5, 0.9);
        s.mode_hz = r.u(25, 60);
        s.mode_zeta = r.u(0.02, 0.08);
        s.mode_mass = r.u(8, 25);
        s.lat_hz = r.u(8, 20);
        s.lat_mass = r.u(15, 40);
        s.tilt = r.u(0, 2) * kPi / 180;
    } else {  // bed, sofa cushion, foam: soft and bouncy
        s.k = r.u(300, 2500);
        s.zeta = r.u(0.05, 0.2);
        s.mu = r.u(0.5, 0.9);
        s.mode_hz = r.u(3, 8);
        s.mode_zeta = r.u(0.1, 0.3);
        s.mode_mass = r.u(5, 20);
        s.lat_hz = r.u(2, 5);
        s.lat_zeta = r.u(0.1, 0.3);
        s.lat_mass = r.u(10, 30);
        s.tilt = r.u(0, 8) * kPi / 180;
    }
    s.tilt_dir = r.u(0, 2 * kPi);
    return s;
}

std::string describe(const pipo::GestureDecision& d);

bool g_gate = true;  // let the gyro sleep while nothing moves, as on the device

struct TrialResult {
    std::vector<Recognised> recognised;  // after the settle time
    std::vector<Recognised> windows;     // every window closed after the settle time
    int settle_false = 0;                // recognised before the scenario began
    bool gyro_off = false;               // the gyro was asleep when it began
};

struct TraceRow {
    double t;
    pipo::ImuSample s;
    bool touch;
};

TrialResult run_trial(const Scenario& sc, const std::string& surface, uint32_t seed, std::vector<TraceRow>* trace,
                      Rng& r) {
    World w;
    Body& b = w.body;
    b.m = r.u(0.035, 0.065);
    const double h = b.top_z - b.base_z;
    b.inertia = {b.m / 12 * (4 * b.half_d * b.half_d + h * h), b.m / 12 * (4 * b.half_w * b.half_w + h * h),
                 b.m / 12 * (4 * b.half_w * b.half_w + 4 * b.half_d * b.half_d)};
    b.imu = {r.u(-0.008, 0.008), r.u(-0.008, 0.008), r.u(-0.005, 0.015)};
    w.surf = make_surface(surface == "hand" ? "desk" : surface, r);
    w.hand.k = r.u(800, 2500);
    w.hand.zeta = r.u(0.4, 0.9);
    w.hand.rot_hz = r.u(20, 40);
    w.hand.tremor_mm = r.u(0.005, 0.05);
    w.hand.tremor_deg = r.u(0.03, 0.2);
    w.hand.tremor_hz = r.u(8, 12);
    w.finger.k = r.u(800, 3000);
    w.finger.mu = r.u(0.4, 1.0);

    double settle = 1.5;
    if (sc.start == Start::kSurface) {
        w.place_on_surface();
    } else if (sc.start == Start::kHeld) {
        w.has_surface = false;
        w.place_in_air(0.3);
    } else {
        w.place_in_air(-b.base_z + 0.08);
    }

    Imu imu;
    imu.p.accel_bias = {r.n(0.012), r.n(0.012), r.n(0.012)};
    imu.p.accel_scale = {1 + r.n(0.01), 1 + r.n(0.01), 1 + r.n(0.01)};
    imu.p.gyro_bias = {r.n(0.3), r.n(0.3), r.n(0.3)};
    const V3 rest_g = rotate(conj(b.q), {0, 0, 1});
    // Calibrated at boot on this pose, or level somewhere else.
    const V3 boot_g = r.chance(0.7) ? rest_g : V3{0, 0, 1};
    imu.calibrate_mount({boot_g.x * imu.p.accel_scale.x + imu.p.accel_bias.x,
                         boot_g.y * imu.p.accel_scale.y + imu.p.accel_bias.y,
                         boot_g.z * imu.p.accel_scale.z + imu.p.accel_bias.z});
    imu.prime(rest_g);

    TouchSensor touch;
    touch.on_delay = r.u(0.01, 0.06);
    touch.off_delay = r.u(0.01, 0.06);

    TrialResult res;
    Firmware fw;
    fw.gate = g_gate;
    const uint32_t frame_ms = r.chance(0.5) ? 33 : 50;

    const double dt = w.surf.k > 2e4 ? 1e-4 : 2e-4;
    const int per_sample = static_cast<int>(std::lround(0.005 / dt));
    std::mt19937 noise(seed ^ 0x9e3779b9U);
    const double end = sc.duration + 2.5;
    double next_frame = -settle + frame_ms / 1000.0;
    uint32_t now_ms = 1000;
    int step = 0;
    bool touch_out = false;
    for (double t = -settle; t < end; t += dt, ++step) {
        Input in;
        if (sc.start != Start::kSurface && t < 0) in.hand = true;
        sc.drive(t, in);
        w.step(t, dt, in);
        imu.feed(dt, w.accel_g(), w.gyro_dps());
        touch_out = touch.update(w.touching, dt);
        if (step % per_sample == per_sample - 1) {
            const pipo::ImuSample s = imu.sample(noise);
            fw.push_sample(s);
            if (trace) trace->push_back({t, s, touch_out});
        }
        if (t >= next_frame) {
            if (t <= 0) res.gyro_off = !fw.gyro_on();
            now_ms = 1000 + static_cast<uint32_t>(std::lround((t + settle) * 1000));
            float roll, pitch, yaw;
            imu.ahrs.euler(&roll, &pitch, &yaw);
            fw.set_euler(roll, pitch);
            if (trace && !trace->empty()) {
                for (auto it = trace->rbegin(); it != trace->rend() && it->t > t - frame_ms / 1000.0; ++it) {
                    it->s.roll = roll;
                    it->s.pitch = pitch;
                }
            }
            fw.frame(now_ms, touch_out, t);
            next_frame += (frame_ms + static_cast<uint32_t>(r.u(0, 3))) / 1000.0;
        }
    }
    if (std::getenv("DUMP_WINDOWS")) {
        for (const auto& win : fw.windows) {
            const auto& d = win.d;
            std::printf("W\t%s\t%s\t%.3f\tg=%.1f\tz=%.3f\txy=%.3f\tpush=%.3f\tlin=%.3f\ttilt=%.1f\tlift=%.2f\ttp=%u\tk=%u\tr=%u\tst=%u\tdecay=%.2f\tw=%u\n",
                        sc.name.c_str(), surface.c_str(), win.t, d.peak_gyro, d.peak_z, d.peak_xy, d.push, d.peak_lin,
                        d.peak_tilt, d.lift_cm, d.touch_pct, d.taps, d.reversals, d.strong_ms, d.decay, d.window_ms);
        }
    }
    for (const auto& win : fw.windows) {
        if (win.t >= 0) res.windows.push_back(win);
    }
    for (const auto& rec : fw.recognised) {
        if (rec.t < 0) {
            ++res.settle_false;
            if (std::getenv("SETTLE_DEBUG")) std::printf("settle %s/%s %.3fs %s\n", sc.name.c_str(), surface.c_str(), rec.t, describe(rec.d).c_str());
        } else {
            res.recognised.push_back(rec);
        }
    }
    return res;
}

uint32_t seed_for(size_t scenario, const std::string& surface, int trial) {
    uint32_t h = 2166136261U;
    auto mix = [&](uint32_t v) { h = (h ^ v) * 16777619U; };
    mix(static_cast<uint32_t>(scenario));
    for (char c : surface) mix(static_cast<uint8_t>(c));
    mix(static_cast<uint32_t>(trial));
    return h;
}

std::string describe(const pipo::GestureDecision& d) {
    char buf[256];
    int n = std::snprintf(buf, sizeof buf, "%s c%u w%u g%.0f z%.2f xy%.2f t%.0f tp%u r%u k%u |", gname(d.kind),
                          d.confidence, d.window_ms, d.peak_gyro, d.peak_z, d.peak_xy, d.peak_tilt, d.touch_pct,
                          d.reversals, d.taps);
    for (int i = 0; i < pipo::kGestureCount && n < static_cast<int>(sizeof buf) - 16; ++i) {
        if (d.scores[i] >= 0.3f) {
            n += std::snprintf(buf + n, sizeof buf - n, " %s%.2f", gname(static_cast<GestureKind>(i)), d.scores[i]);
        }
    }
    return buf;
}

}  // namespace

int main(int argc, char** argv) {
    int trials = 40;
    std::string only;
    bool verbose = false;
    const char* trace_args[4] = {};
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "-n") && i + 1 < argc) trials = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "-o") && i + 1 < argc) only = argv[++i];
        else if (!std::strcmp(argv[i], "-v")) verbose = true;
        else if (!std::strcmp(argv[i], "--gyro-always")) g_gate = false;
        else if (!std::strcmp(argv[i], "--trace") && i + 4 < argc) {
            for (int k = 0; k < 4; ++k) trace_args[k] = argv[++i];
        } else {
            std::fprintf(stderr, "usage: %s [-n trials] [-o name-filter] [-v] [--gyro-always] [--trace scenario surface run out.csv]\n",
                         argv[0]);
            return 2;
        }
    }

    const auto lib = library();
    const char* surfaces_surface[] = {"desk", "mat", "bed"};

    if (trace_args[0]) {
        const std::string want = trace_args[0], surface = trace_args[1];
        const int run = std::atoi(trace_args[2]);
        for (size_t i = 0; i < lib.size(); ++i) {
            Rng probe(1);
            if (lib[i](probe, surface).name != want) continue;
            const uint32_t seed = seed_for(i, surface, run);
            Rng r(seed);
            const Scenario sc = lib[i](r, surface);
            std::vector<TraceRow> rows;
            const TrialResult res = run_trial(sc, surface, seed, &rows, r);
            FILE* f = std::fopen(trace_args[3], "w");
            if (!f) return 1;
            std::fprintf(f, "t,ax,ay,az,gx,gy,gz,roll,pitch,touch\n");
            for (const auto& row : rows) {
                std::fprintf(f, "%.4f,%.4f,%.4f,%.4f,%.2f,%.2f,%.2f,%.1f,%.1f,%d\n", row.t, row.s.ax, row.s.ay, row.s.az,
                             row.s.gx, row.s.gy, row.s.gz, row.s.roll, row.s.pitch, row.touch ? 1 : 0);
            }
            std::fclose(f);
            for (const auto& rec : res.recognised) std::printf("%.2fs %s\n", rec.t, describe(rec.d).c_str());
            if (res.recognised.empty()) std::printf("nothing recognised\n");
            return 0;
        }
        std::fprintf(stderr, "no scenario named \"%s\"\n", want.c_str());
        return 2;
    }

    // Columns of the confusion matrix.
    const GestureKind cols[] = {GestureKind::kPat,  GestureKind::kDoubleTap, GestureKind::kSwipe,
                                GestureKind::kShake, GestureKind::kPickup,  GestureKind::kHug,
                                GestureKind::kFlip, GestureKind::kKnock,     GestureKind::kNone};
    constexpr int kCols = sizeof(cols) / sizeof(cols[0]);
    auto col_of = [&](GestureKind k) {
        for (int i = 0; i < kCols; ++i) {
            if (cols[i] == k) return i;
        }
        return kCols - 1;
    };

    int scored = 0, correct = 0, extra = 0, settle_false = 0, runs = 0, asleep = 0;
    int fp_runs = 0, fp_total = 0;  // runs that should recognise nothing
    std::map<std::string, std::pair<int, int>> per_gesture;  // wanted gesture -> (correct, runs)
    std::printf("%-24s %-5s %5s  ", "scenario", "where", "ok");
    for (int c = 0; c < kCols; ++c) std::printf("%7s", gname(cols[c]));
    std::printf("  extra\n");
    for (size_t i = 0; i < lib.size(); ++i) {
        Rng probe(1);
        const Scenario proto = lib[i](probe, "desk");
        if (!only.empty() && proto.name.find(only) == std::string::npos) continue;
        std::vector<std::string> where;
        if (proto.start == Start::kHeld) {
            where = {"hand"};
        } else {
            where.assign(std::begin(surfaces_surface), std::end(surfaces_surface));
        }
        for (const auto& surface : where) {
            int counts[kCols] = {};
            int ok = 0, n_extra = 0;
            bool is_scored = false;
            std::vector<std::string> misses;
            for (int trial = 0; trial < trials; ++trial) {
                const uint32_t seed = seed_for(i, surface, trial);
                Rng r(seed);
                const Scenario sc = lib[i](r, surface);
                const TrialResult res = run_trial(sc, surface, seed, nullptr, r);
                settle_false += res.settle_false;
                ++runs;
                asleep += res.gyro_off;
                const GestureKind first = res.recognised.empty() ? GestureKind::kNone : res.recognised.front().kind;
                ++counts[col_of(first)];
                if (res.recognised.size() > 1) ++n_extra;
                is_scored = !sc.want.empty();
                bool good = sc.want.empty();
                for (GestureKind k : sc.want) good = good || k == first;
                good = good && res.recognised.size() <= 1;
                if (good) ++ok;
                if (is_scored) {
                    auto& pg = per_gesture[gname(sc.want.front())];
                    pg.second++;
                    if (good) pg.first++;
                    if (sc.want.front() == GestureKind::kNone) {
                        ++fp_runs;
                        if (!good) ++fp_total;
                    }
                }
                if (!good && verbose) {
                    std::string line = "    run " + std::to_string(trial) + ":";
                    for (const auto& rec : res.recognised) {
                        char tb[16];
                        std::snprintf(tb, sizeof tb, " @%.2fs ", rec.t);
                        line += tb + describe(rec.d);
                    }
                    if (res.recognised.empty()) {
                        line += " nothing;";
                        int shown = 0;
                        for (const auto& win : res.windows) {
                            if (shown++ == 3) break;
                            char tb[16];
                            std::snprintf(tb, sizeof tb, " @%.2fs ", win.t);
                            line += tb + describe(win.d);
                        }
                        if (res.windows.empty()) line += " no window opened";
                    }
                    misses.push_back(line);
                }
            }
            if (is_scored) {
                scored += trials;
                correct += ok;
                extra += n_extra;
            }
            std::printf("%-24s %-5s %4.0f%%  ", proto.name.c_str(), surface.c_str(),
                        is_scored ? 100.0 * ok / trials : -1.0);
            for (int c = 0; c < kCols; ++c) {
                if (counts[c]) std::printf("%7d", counts[c]);
                else std::printf("%7s", ".");
            }
            std::printf("  %5d%s\n", n_extra, is_scored ? "" : "  (not scored)");
            for (const auto& m : misses) std::printf("%s\n", m.c_str());
        }
    }
    std::printf("\nper gesture:");
    for (const auto& kv : per_gesture) {
        std::printf("  %s %.0f%%", kv.first.c_str(), 100.0 * kv.second.first / kv.second.second);
    }
    std::printf("\noverall %.1f%% of %d scored runs, %d with a second recognition, %d false during settling\n",
                scored ? 100.0 * correct / scored : 0.0, scored, extra, settle_false);
    std::printf("gyro asleep at the start of %d of %d runs\n", asleep, runs);
    std::printf("false recognitions where nothing should happen: %d of %d runs\n", fp_total, fp_runs);

    // Targets for the full suite; a filtered run is for looking, not judging.
    if (!only.empty() || trials < 20) return 0;
    bool pass = scored > 0 && correct >= 0.95 * scored && settle_false == 0 && extra <= 0.01 * scored &&
                fp_total <= 0.01 * fp_runs;
    for (const auto& kv : per_gesture) pass = pass && kv.second.first >= 0.88 * kv.second.second;
    std::printf("%s (targets: 95%% overall, 88%% per gesture, at most 1%% false or repeated)\n",
                pass ? "PASS" : "FAIL");
    return pass ? 0 : 1;
}
