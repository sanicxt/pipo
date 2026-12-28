// Host simulator for the Pipo face engine.
//
//   face_sim <scenario> <out.bin> [depth 0-100] [transition 0-4] [edges 0-2] [eye style 0-2]
//
// Writes one 1024-byte u8g2 frame per rendered frame (~30 FPS) to
// out.bin; render.py turns that into a GIF and a contact sheet.
// Scenarios: tour, gaze, fx, trio, sleep, gallery, acts, pick:<expr>[=<mouth>],...,
// morph:<from>,<to>, bench.
// Labelled frames are listed in out.bin.labels ("<frame> <name>").

#include "pipo/mochi_eyes_engine.hpp"
#include "sim_backend.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <functional>
#include <string>
#include <vector>

using namespace pipo;

namespace {

const char* const kExprNames[] = {
    "normal", "angry", "glee", "happy", "sad", "worried", "focused",
    "annoyed", "surprised", "skeptic", "frustrated", "unimpressed",
    "sleepy", "suspicious", "squint", "furious", "scared", "awe",
    "joy", "serene", "squeeze", "blank", "sparkle",
};
constexpr int kNamed = sizeof(kExprNames) / sizeof(kExprNames[0]);

const char* expr_name(int e) { return e < kNamed ? kExprNames[e] : "?"; }

int expr_from_name(const std::string& n) {
  for (int i = 0; i < EXPR_COUNT && i < kNamed; ++i) {
    if (n == kExprNames[i]) return i;
  }
  return std::atoi(n.c_str());
}

struct Sim {
  SimDisplayBackend display;
  MochiEyesEngine eyes;
  uint32_t now = 1000;
  FILE* labels = nullptr;

  explicit Sim(FILE* out) : display(out), eyes(display) {}

  // Tags the most recent frame.
  void label(const std::string& name) {
    if (labels) std::fprintf(labels, "%d %s\n", display.frames() - 1, name.c_str());
  }

  void run_ms(uint32_t ms) {
    const uint32_t end = now + ms;
    while (now < end) {
      now += 33;  // app_main ticks at ~30 FPS
      eyes.update(now);
    }
  }

  // Same call sequence as CommandRouter's set_expression lambda.
  void expr(int mood, int gaze, int mouth, Expression e) {
    eyes.reset_emotions();
    eyes.set_curiosity(false);
    eyes.set_sweat(false);
    eyes.set_eyebrows(false);
    eyes.set_knocked(false);
    eyes.set_position(0);
    eyes.set_mood(mood);
    eyes.set_position(gaze);
    eyes.set_mouth_type(mouth);
    eyes.setExpression(e);
  }
};

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::fprintf(stderr, "usage: %s <tour|gaze|fx|sleep> <out.bin> [depth] [style]\n", argv[0]);
    return 1;
  }
  const std::string scenario = argv[1];
  FILE* out = std::fopen(argv[2], "wb");
  if (!out) return 1;
  std::srand(7);

  Sim sim(out);
  const std::string label_path = std::string(argv[2]) + ".labels";
  sim.labels = std::fopen(label_path.c_str(), "w");
  sim.eyes.begin();
#ifndef SIM_OLD_ENGINE
  if (argc > 3) sim.eyes.set_depth_amount(std::atoi(argv[3]) / 100.0f);
  if (argc > 4) sim.eyes.set_transition_style(std::atoi(argv[4]));
  if (argc > 5) sim.eyes.set_eye_edges(std::atoi(argv[5]));
  if (argc > 6) sim.eyes.set_eye_style(std::atoi(argv[6]));
#endif
  sim.run_ms(800);

  if (scenario == "tour") {
    struct Step { int mood, gaze, mouth; Expression e; };
    const Step steps[] = {
        {HAPPY, 0, 1, EXPR_HAPPY},      {ANGRY, 0, 5, EXPR_ANGRY},
        {DEFAULT, 0, 4, EXPR_SURPRISED}, {TIRED, 0, 2, EXPR_SAD},
        {DEFAULT, 0, 2, EXPR_SKEPTIC},   {HAPPY, 0, 7, EXPR_GLEE},
        {DEFAULT, 0, 10, EXPR_SCARED},   {DEFAULT, 0, 9, EXPR_ANNOYED},
        {TIRED, POS_SW, 5, EXPR_SLEEPY}, {DEFAULT, 0, 1, EXPR_NORMAL},
    };
    for (const auto& s : steps) {
      sim.expr(s.mood, s.gaze, s.mouth, s.e);
      sim.run_ms(1300);
    }
  } else if (scenario == "gaze") {
    const int dirs[] = {POS_E, POS_W, POS_NE, POS_SW, POS_N, POS_S, 0};
    for (int d : dirs) {
      sim.eyes.set_position(d);
      sim.run_ms(900);
    }
#ifndef SIM_OLD_ENGINE
    sim.eyes.set_imu_tilt(0.0f, 30.0f);
    sim.run_ms(900);
    sim.eyes.set_imu_tilt(0.0f, 0.0f);
    sim.run_ms(600);
#endif
  } else if (scenario == "fx") {
    sim.expr(DEFAULT, 0, 3, EXPR_NORMAL);
    sim.eyes.anim_love();
    sim.run_ms(1800);
    sim.expr(DEFAULT, 0, 4, EXPR_NORMAL);
    sim.eyes.anim_confused();
    sim.run_ms(1800);
    sim.eyes.reset_emotions();
    sim.eyes.anim_laugh();
    sim.run_ms(2000);
    sim.eyes.reset_emotions();
    sim.eyes.set_knocked(true);
    sim.run_ms(1800);
    sim.expr(DEFAULT, 0, 1, EXPR_NORMAL);
    sim.eyes.trigger_uwu();
    sim.run_ms(1400);
    sim.expr(DEFAULT, 0, 1, EXPR_NORMAL);
    sim.eyes.trigger_xd();
    sim.run_ms(1400);
    sim.expr(DEFAULT, 0, 1, EXPR_NORMAL);
    sim.eyes.anim_cry();
    sim.run_ms(1500);
    sim.expr(DEFAULT, 0, 1, EXPR_NORMAL);
    sim.run_ms(800);
  } else if (scenario == "trio") {
    // Steady-state and mid-animation frames of knocked, uwu and xd.
    const char* names[] = {"knocked", "uwu", "xd"};
    for (int k = 0; k < 3; ++k) {
      sim.expr(DEFAULT, 0, 1, EXPR_NORMAL);
      sim.run_ms(600);
      if (k == 0) sim.eyes.set_knocked(true);
      if (k == 1) sim.eyes.trigger_uwu();
      if (k == 2) sim.eyes.trigger_xd();
      for (int t = 0; t < 6; ++t) {
        sim.run_ms(231);
        sim.label(std::string(names[k]) + " +" + std::to_string((t + 1) * 231));
      }
      sim.eyes.set_position(POS_E);
      sim.run_ms(700);
      sim.label(std::string(names[k]) + " look E");
      sim.eyes.set_position(POS_NW);
      sim.run_ms(700);
      sim.label(std::string(names[k]) + " look NW");
      sim.eyes.set_position(0);
    }
  } else if (scenario == "mouths") {
    // Cry, then the talk / chew / wobble mouth animations.
    sim.expr(DEFAULT, 0, 1, EXPR_NORMAL);
    sim.run_ms(500);
    sim.eyes.anim_cry();
    sim.label("cry");
    sim.run_ms(2500);
    const char* names[] = {"talk", "chew", "wobble"};
    for (int a = 1; a <= 3; ++a) {
      sim.expr(DEFAULT, 0, 1, EXPR_NORMAL);
      sim.run_ms(400);
      sim.eyes.start_mouth_anim(a, 2000);
      sim.label(names[a - 1]);
      sim.run_ms(2300);
    }
  } else if (scenario == "sleep") {
    sim.expr(HAPPY, 0, 1, EXPR_HAPPY);
    sim.run_ms(1000);
    sim.eyes.trigger_sleep();
    uint32_t start = sim.now;
    while (!sim.eyes.is_sleep_done() && sim.now - start < 4000) {
      sim.now += 16;
      sim.eyes.update(sim.now);
    }
    std::printf("sleep done after %u ms\n", sim.now - start);
  } else if (scenario == "gallery") {
    // Every expression, settled, one labelled frame each.
    for (int e = 0; e < EXPR_COUNT; ++e) {
      sim.expr(DEFAULT, 0, 1, static_cast<Expression>(e));
      sim.run_ms(1500);
      sim.label(expr_name(e));
    }
  } else if (scenario == "idle") {
    // A minute of neutral: random looks and small acts.
    sim.run_ms(60000);
  } else if (scenario == "acts") {
    // Every look, effects included, playing its act; six labelled frames each.
    const auto play = [&](const char* name, const std::function<void()>& effect, Expression e) {
      sim.expr(DEFAULT, 0, 1, e);
      if (effect) effect();
      for (int i = 0; i < 6; ++i) {
        sim.run_ms(560);
        sim.label(std::string(name) + " " + std::to_string((i + 1) * 560));
      }
    };
    for (int e = 0; e < EXPR_COUNT; ++e) play(expr_name(e), nullptr, static_cast<Expression>(e));
    play("uwu", [&] { sim.eyes.trigger_uwu(); }, EXPR_NORMAL);
    play("xd", [&] { sim.eyes.trigger_xd(); }, EXPR_NORMAL);
    play("knocked", [&] { sim.eyes.set_knocked(true); }, EXPR_NORMAL);
    play("cry", [&] { sim.eyes.anim_cry(); }, EXPR_NORMAL);
    play("love", [&] { sim.eyes.anim_love(); }, EXPR_NORMAL);
    play("curious", [&] { sim.eyes.set_curiosity(true); }, EXPR_NORMAL);
    play("confused", [&] { sim.eyes.anim_confused(); }, EXPR_NORMAL);
    play("nervous", [&] { sim.eyes.set_sweat(true); }, EXPR_WORRIED);
    play("raised", [&] { sim.eyes.set_eyebrows(true); }, EXPR_NORMAL);
    play("laugh", [&] { sim.eyes.anim_laugh(); }, EXPR_NORMAL);
  } else if (scenario.rfind("pick:", 0) == 0) {
    // pick:<expr>[=<mouth>],... — settled frame of each, with its mouth
    // type (1-based; default: the expression's own).
    std::string spec = scenario.substr(5) + ",";
    for (size_t pos; (pos = spec.find(',')) != std::string::npos; spec.erase(0, pos + 1)) {
      const std::string item = spec.substr(0, pos);
      if (item.empty()) continue;
      const size_t eq = item.find('=');
      const int e = expr_from_name(item.substr(0, eq));
      const int mouth = eq == std::string::npos ? 1 : std::atoi(item.c_str() + eq + 1);
      sim.expr(DEFAULT, 0, mouth, static_cast<Expression>(e));
      if (eq != std::string::npos) sim.eyes.set_mouth_type(mouth);
      sim.run_ms(1500);
      sim.label(item);
    }
  } else if (scenario.rfind("morph:", 0) == 0) {
    // morph:<from>,<to> — settle on one expression, then switch.
    const std::string spec = scenario.substr(6);
    const size_t comma = spec.find(',');
    const int from = expr_from_name(spec.substr(0, comma));
    const int to = comma == std::string::npos ? 0 : expr_from_name(spec.substr(comma + 1));
    sim.expr(DEFAULT, 0, 1, static_cast<Expression>(from));
    sim.run_ms(1500);
    sim.label(expr_name(from));
    sim.expr(DEFAULT, 0, 1, static_cast<Expression>(to));
    for (int i = 0; i < 30; ++i) {
      sim.run_ms(33);
      sim.label("+" + std::to_string((i + 1) * 33) + "ms");
    }
  } else if (scenario == "ftime") {
    // Per-frame host time through the tour, to compare idle frames with
    // transition frames (relative only; the device has no FPU).
    struct Step { int mood, mouth; Expression e; };
    const Step steps[] = {{HAPPY, 1, EXPR_HAPPY}, {ANGRY, 5, EXPR_ANGRY}, {DEFAULT, 4, EXPR_SURPRISED},
                          {TIRED, 2, EXPR_SAD},   {DEFAULT, 2, EXPR_SKEPTIC}, {HAPPY, 7, EXPR_GLEE}};
    for (const auto& st : steps) {
      sim.expr(st.mood, 0, st.mouth, st.e);
      for (int f = 0; f < 40; ++f) {
        struct timespec a, b;
        clock_gettime(CLOCK_MONOTONIC, &a);
        sim.now += 33;
        sim.eyes.update(sim.now);
        clock_gettime(CLOCK_MONOTONIC, &b);
        const double us = ((b.tv_sec - a.tv_sec) * 1e6 + (b.tv_nsec - a.tv_nsec) / 1e3);
        std::printf("%s %d %.2f\n", expr_name(st.e), f, us);
      }
    }
  } else if (scenario == "bench") {
    // Host timing only: relative before/after comparisons, not device ms.
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (int rep = 0; rep < 20; ++rep) {
      for (int e = 0; e < EXPR_COUNT; ++e) {
        sim.expr(DEFAULT, rep % 9, 1, static_cast<Expression>(e));
        sim.run_ms(400);
      }
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    const double us = (t1.tv_sec - t0.tv_sec) * 1e6 + (t1.tv_nsec - t0.tv_nsec) / 1e3;
    std::printf("bench: %.2f us/frame (host)\n", us / sim.display.frames());
  } else {
    std::fprintf(stderr, "unknown scenario\n");
    return 1;
  }

  std::fclose(out);
  if (sim.labels) std::fclose(sim.labels);
  std::printf("%d frames\n", sim.display.frames());
  return 0;
}
