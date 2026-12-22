// Host test for the gesture classifier (components/pipo_core/src/gesture_classifier.cpp).
// Synthesises IMU and touch traces at the firmware's 33 ms tick and checks
// what each one is classified as. Run with tools/gesture_sim/test.sh.
//
// The traces are idealised: sensor noise, a resting gravity vector that
// follows the tilt, and the motion of each gesture on top. Add a case here
// when a real-world motion is misclassified, before tuning the classifier.

#include <cmath>
#include <cstdio>
#include <functional>
#include <random>
#include <string>
#include <vector>

#include "pipo/gesture_classifier.hpp"

using pipo::GestureClassifier;
using pipo::GestureDecision;
using pipo::GestureKind;
using pipo::GestureThresholds;
using pipo::ImuSample;

namespace {

constexpr uint32_t kTick = 33;
constexpr float kPi = 3.14159265f;
constexpr float kDeg = kPi / 180.0f;

// Motion at time t (ms from the start of the trace).
struct Frame {
    float roll = 0.0f;          // deg; gravity follows it
    float lx = 0.0f, ly = 0.0f, lz = 0.0f;  // linear acceleration, g
    float gx = 0.0f, gy = 0.0f, gz = 0.0f;  // deg/s
    bool touch = false;
    bool weightless = false;  // free fall: the accelerometer reads ~0
};
using Motion = std::function<Frame(uint32_t)>;

const char* name(GestureKind k) {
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

// Runs 1 s of rest, the motion for `ms`, then 2 s of rest, the way
// GestureService does: one touch read per 33 ms frame and, with an IMU, the
// 200 Hz FIFO samples that arrived during the frame. Returns every window
// the classifier closed.
std::vector<GestureDecision> run(const Motion& motion, uint32_t ms, bool imu, const GestureThresholds& t,
                                 float rest_roll = 0.0f) {
    constexpr uint32_t kSample = 5;
    GestureClassifier c;
    std::mt19937 rng(7);
    std::normal_distribution<float> acc_noise(0.0f, 0.012f), gyro_noise(0.0f, 1.5f);
    std::vector<GestureDecision> out;
    Frame rest;
    rest.roll = rest_roll;
    Frame last = rest;  // the pose a motion ends in is held afterwards
    auto at = [&](uint32_t time) {
        if (time >= 1000 && time < 1000 + ms) {
            last = motion(time - 1000);
            return last;
        }
        Frame f = time < 1000 ? rest : last;
        f.lx = f.ly = f.lz = f.gx = f.gy = f.gz = 0.0f;
        f.touch = false;
        f.weightless = false;
        return f;
    };
    uint32_t blocked_until = 0;
    const uint32_t total = 1000 + ms + 2000;
    for (uint32_t now = kTick; now < total; now += kTick) {
        const bool touch = at(now).touch;
        const bool armed = now >= blocked_until;
        GestureDecision d;
        if (!imu) {
            d = c.update(now, nullptr, touch, t, armed);
        } else {
            for (uint32_t ts = now - kTick + kSample; ts <= now; ts += kSample) {
                const Frame f = at(ts);
                ImuSample s;
                s.roll = f.roll;
                s.pitch = 0.0f;
                const float g = f.weightless ? 0.0f : 1.0f;
                s.ax = g * std::sin(f.roll * kDeg) + f.lx + acc_noise(rng);
                s.ay = f.ly + acc_noise(rng);
                s.az = g * std::cos(f.roll * kDeg) + f.lz + acc_noise(rng);
                s.gx = f.gx + gyro_noise(rng);
                s.gy = f.gy + gyro_noise(rng);
                s.gz = f.gz + gyro_noise(rng);
                const GestureDecision r = c.update(ts, &s, touch, t, armed && !d.decided);
                if (r.decided && !d.decided) d = r;
            }
        }
        if (d.decided) out.push_back(d);
        // Like GestureService: no new window while the reaction shows and
        // during the cooldown (default 1.5 s each).
        if (d.kind != GestureKind::kNone) blocked_until = now + 3000;
    }
    return out;
}

int failures = 0;

void expect(const char* label, const std::vector<GestureDecision>& got, GestureKind want) {
    std::string seen;
    GestureKind first = GestureKind::kNone;
    int recognised = 0;
    for (const auto& d : got) {
        char buf[64];
        std::snprintf(buf, sizeof buf, "%s%s(c%u", seen.empty() ? "" : " ", name(d.kind), d.confidence);
        seen += buf;
        // Only the scores that are not noise.
        for (int i = 0; i < pipo::kGestureCount; ++i) {
            if (d.scores[i] < 0.3f) continue;
            std::snprintf(buf, sizeof buf, " %s%.2f", name(static_cast<GestureKind>(i)), d.scores[i]);
            seen += buf;
        }
        std::snprintf(buf, sizeof buf, " t%u r%u)", d.taps, d.reversals);
        seen += buf;
        if (d.kind != GestureKind::kNone) {
            if (recognised++ == 0) first = d.kind;
        }
    }
    const bool ok = first == want && recognised <= 1;
    if (!ok) ++failures;
    std::printf("%-4s %-30s want %-6s got %s\n", ok ? "ok" : "FAIL", label, name(want),
                seen.empty() ? "nothing" : seen.c_str());
}

// A press of the touch sensor from `at` lasting `len` ms.
bool pressed(uint32_t t, uint32_t at, uint32_t len) { return t >= at && t < at + len; }

}  // namespace

int main() {
    const GestureThresholds t;  // firmware defaults
    GestureThresholds short_hold = t;
    short_hold.menu_hold_ms = 1000;  // the shortest hold the app offers
    GestureThresholds two_taps = t;
    two_taps.min_taps = 2;

    expect("rest", run([](uint32_t) { return Frame{}; }, 3000, true, t), GestureKind::kNone);
    expect("rest tilted 20 deg", run([](uint32_t) { Frame f; f.roll = 20; return f; }, 3000, true, t, 20),
           GestureKind::kNone);

    // --- Pat: taps on the head ---
    expect("soft tap (touch, no jolt)", run([](uint32_t ms) {
               Frame f;
               f.touch = pressed(ms, 0, 130);
               return f;
           }, 600, true, t),
           GestureKind::kPat);
    expect("firm tap (touch + jolt)", run([](uint32_t ms) {
               Frame f;
               f.touch = pressed(ms, 0, 150);
               if (ms < 33) f.lz = -0.6f, f.gx = 80;
               else if (ms < 66) f.lz = 0.25f, f.gx = -40;
               return f;
           }, 600, true, t),
           GestureKind::kPat);
    expect("tap, touch-only board", run([](uint32_t ms) {
               Frame f;
               f.touch = pressed(ms, 0, 120);
               return f;
           }, 600, false, t),
           GestureKind::kPat);
    expect("2 taps when a pat needs 2", run([](uint32_t ms) {
               Frame f;
               f.touch = pressed(ms, 0, 100) || pressed(ms, 250, 100);
               return f;
           }, 700, true, two_taps),
           GestureKind::kPat);
    expect("double tap", run([](uint32_t ms) {
               Frame f;
               f.touch = pressed(ms, 0, 100) || pressed(ms, 220, 100);
               return f;
           }, 700, true, t),
           GestureKind::kDoubleTap);
    expect("firm double tap", run([](uint32_t ms) {
               Frame f;
               f.touch = pressed(ms, 0, 100) || pressed(ms, 220, 100);
               if (ms < 33 || (ms >= 231 && ms < 264)) f.lz = -0.5f;
               return f;
           }, 700, true, t),
           GestureKind::kDoubleTap);
    expect("double tap, touch-only board", run([](uint32_t ms) {
               Frame f;
               f.touch = pressed(ms, 0, 100) || pressed(ms, 220, 100);
               return f;
           }, 700, false, t),
           GestureKind::kDoubleTap);
    expect("triple tap when a pat needs 2", run([](uint32_t ms) {
               Frame f;
               f.touch = pressed(ms, 0, 100) || pressed(ms, 220, 100) || pressed(ms, 440, 100);
               return f;
           }, 900, true, two_taps),
           GestureKind::kDoubleTap);
    expect("single tap, 2 taps needed", run([](uint32_t ms) {
               Frame f;
               f.touch = pressed(ms, 0, 100);
               return f;
           }, 700, true, two_taps),
           GestureKind::kNone);
    expect("long press (menu hold)", run([](uint32_t ms) {
               Frame f;
               f.touch = pressed(ms, 0, 1600);
               return f;
           }, 1700, true, t),
           GestureKind::kNone);

    // --- Shake ---
    expect("shake: wrist twist", run([](uint32_t ms) {
               Frame f;
               const float w = std::sin(2 * kPi * 4.0f * ms / 1000.0f);
               f.gz = 380 * w;
               f.lx = 0.5f * w;
               f.roll = 10 * w;
               return f;
           }, 900, true, t),
           GestureKind::kShake);
    expect("shake: side to side slide", run([](uint32_t ms) {
               Frame f;
               const float w = std::sin(2 * kPi * 3.5f * ms / 1000.0f);
               f.lx = 1.1f * w;
               f.gz = 60 * w;
               return f;
           }, 1000, true, t),
           GestureKind::kShake);

    // --- Swipe: finger on the sensor, sideways nudge ---
    expect("swipe", run([](uint32_t ms) {
               Frame f;
               f.touch = pressed(ms, 0, 400);
               if (ms >= 66 && ms < 132) f.lx = 0.7f, f.gz = 40;
               else if (ms >= 132 && ms < 198) f.lx = -0.35f, f.gz = -20;
               return f;
           }, 450, true, t),
           GestureKind::kSwipe);
    expect("sideways knock, no touch", run([](uint32_t ms) {
               Frame f;
               if (ms < 33) f.lx = 0.8f;
               return f;
           }, 300, true, t),
           GestureKind::kKnock);

    // --- Pickup ---
    expect("pickup: lift and tilt", run([](uint32_t ms) {
               Frame f;
               if (ms < 200) f.lz = 0.3f;                   // push up
               else if (ms < 330) f.lz = -0.15f;            // slow down
               const float k = std::min(1.0f, ms / 500.0f);  // tilt towards the face
               f.roll = 40 * k;
               f.gx = ms < 500 ? 80.0f : 0.0f;
               if (ms >= 600) f.gx = 6 * std::sin(ms * 0.05f);  // hand tremor
               return f;
           }, 1500, true, t),
           GestureKind::kPickup);
    expect("pickup: fast tilt (250 dps)", run([](uint32_t ms) {
               Frame f;
               const float k = std::min(1.0f, ms / 200.0f);
               f.roll = 50 * k;
               f.gx = ms < 200 ? 250.0f : 0.0f;
               return f;
           }, 1200, true, t),
           GestureKind::kPickup);
    expect("pickup: straight lift", run([](uint32_t ms) {
               Frame f;
               if (ms < 250) f.lz = 0.25f;
               else if (ms < 400) f.lz = -0.12f;
               return f;
           }, 1200, true, t),
           GestureKind::kPickup);
    expect("set down from 40 deg", run([](uint32_t ms) {
               Frame f;
               if (ms < 200) f.lz = -0.2f;          // lowering
               else if (ms < 330) f.lz = 0.25f;     // slowing down
               f.roll = 40 * (1.0f - std::min(1.0f, ms / 400.0f));
               f.gx = ms < 400 ? -100.0f : 0.0f;
               if (ms >= 400 && ms < 433) f.lz = 0.5f;  // touchdown
               return f;
           }, 1000, true, t, 40),
           GestureKind::kNone);

    // --- Knock and flip (spin and toss are retired and must not fire) ---
    expect("knock on the desk", run([](uint32_t ms) {
               Frame f;
               if (ms < 33) f.lz = 0.45f, f.lx = 0.2f;
               else if (ms < 66) f.lz = -0.15f;
               return f;
           }, 300, true, t),
           GestureKind::kKnock);
    expect("sharp 10 ms knock", run([](uint32_t ms) {
               Frame f;
               if (ms >= 12 && ms < 22) f.lz = 0.9f, f.lx = 0.3f;
               return f;
           }, 300, true, t),
           GestureKind::kKnock);
    expect("hard knock (clips at 2 g)", run([](uint32_t ms) {
               Frame f;
               if (ms >= 5 && ms < 20) f.lz = 1.0f, f.lx = 0.6f;  // 2 g total, the sensor limit
               return f;
           }, 300, true, t),
           GestureKind::kKnock);
    expect("sharp 10 ms tap on the head", run([](uint32_t ms) {
               Frame f;
               f.touch = pressed(ms, 0, 120);
               if (ms >= 12 && ms < 22) f.lz = -1.2f;
               return f;
           }, 600, true, t),
           GestureKind::kPat);
    expect("spin on the desk (retired)", run([](uint32_t ms) {
               Frame f;
               f.gz = ms < 800 ? 140.0f : 0.0f;
               return f;
           }, 1000, true, t),
           GestureKind::kNone);
    expect("small turn (40 deg)", run([](uint32_t ms) {
               Frame f;
               f.gz = ms < 400 ? 100.0f : 0.0f;
               return f;
           }, 600, true, t),
           GestureKind::kNone);
    expect("flip upside down", run([](uint32_t ms) {
               Frame f;
               if (ms < 200) f.lz = 0.25f;
               const float k = std::min(1.0f, ms / 600.0f);
               f.roll = 180 * k;
               f.gx = ms < 600 ? 300.0f : 0.0f;
               return f;
           }, 1500, true, t),
           GestureKind::kFlip);
    expect("turn back over", run([](uint32_t ms) {
               Frame f;
               f.roll = 180 * (1.0f - std::min(1.0f, ms / 600.0f));
               f.gx = ms < 600 ? -300.0f : 0.0f;
               return f;
           }, 1500, true, t, 180),
           GestureKind::kNone);
    expect("tap while upside down", run([](uint32_t ms) {
               Frame f;
               f.roll = 180;
               f.touch = pressed(ms, 0, 120);
               return f;
           }, 600, true, t, 180),
           GestureKind::kPat);
    expect("toss: a pickup now", run([](uint32_t ms) {
               Frame f;
               if (ms < 132) f.lz = 0.6f;                     // throw
               else if (ms < 462) f.weightless = true;        // in the air
               else if (ms < 528) f.lz = 1.2f;                // catch
               f.gx = ms < 462 ? 40.0f : 0.0f;
               return f;
           }, 900, true, t),
           GestureKind::kPickup);

    // --- Fusion: the same motion with the head held ---
    expect("rock while holding the head (retired)", run([](uint32_t ms) {
               Frame f;
               f.touch = true;
               const float w = 2 * kPi * 1.2f;
               f.roll = 12 * std::sin(w * ms / 1000.0f);
               f.gx = 12 * w * std::cos(w * ms / 1000.0f);
               return f;
           }, 1000, true, t),
           GestureKind::kNone);
    expect("gentle rock while holding (retired)", run([](uint32_t ms) {
               Frame f;
               f.touch = true;
               const float w = 2 * kPi * 1.0f;
               f.roll = 9 * std::sin(w * ms / 1000.0f);
               f.gx = 9 * w * std::cos(w * ms / 1000.0f);
               return f;
           }, 1000, true, t),
           GestureKind::kNone);
    expect("hug with a 1 s menu hold", run([](uint32_t ms) {
               Frame f;
               f.touch = true;
               if (ms < 200) f.lz = 0.3f;
               else if (ms < 330) f.lz = -0.15f;
               f.roll = 40 * std::min(1.0f, ms / 500.0f);
               f.gx = ms < 500 ? 80.0f : 0.0f;
               return f;
           }, 1500, true, short_hold),
           GestureKind::kHug);
    expect("rock without touch", run([](uint32_t ms) {
               Frame f;
               const float w = 2 * kPi * 1.2f;
               f.roll = 12 * std::sin(w * ms / 1000.0f);
               f.gx = 12 * w * std::cos(w * ms / 1000.0f);
               return f;
           }, 1000, true, t),
           GestureKind::kNone);
    expect("hug: lift holding the head", run([](uint32_t ms) {
               Frame f;
               f.touch = true;
               if (ms < 200) f.lz = 0.3f;
               else if (ms < 330) f.lz = -0.15f;
               const float k = std::min(1.0f, ms / 500.0f);
               f.roll = 40 * k;
               f.gx = ms < 500 ? 80.0f : 0.0f;
               return f;
           }, 1500, true, t),
           GestureKind::kHug);
    expect("shake while holding the head", run([](uint32_t ms) {
               Frame f;
               f.touch = true;
               const float w = std::sin(2 * kPi * 4.0f * ms / 1000.0f);
               f.gz = 380 * w;
               f.lx = 0.5f * w;
               return f;
           }, 900, true, t),
           GestureKind::kShake);

    // --- Things that are not gestures ---
    expect("typing on the desk", run([](uint32_t ms) {
               Frame f;
               f.lz = (ms / 33) % 3 == 0 ? 0.05f : 0.0f;
               return f;
           }, 3000, true, t),
           GestureKind::kNone);
    expect("slow drift 15 deg", run([](uint32_t ms) {
               Frame f;
               f.roll = 15.0f * ms / 3000.0f;
               f.gx = 5;
               return f;
           }, 3000, true, t),
           GestureKind::kNone);

    if (failures) {
        std::printf("%d case(s) failed\n", failures);
        return 1;
    }
    std::printf("all cases pass\n");
    return 0;
}
