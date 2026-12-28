#include "pipo/mochi_eyes_engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <initializer_list>

#ifdef ESP_PLATFORM
#include "esp_log.h"
#include "esp_timer.h"
#endif

namespace pipo {

namespace {

// Short wind-up played before the new expression lands.
enum AnticKind : uint8_t {
  ANTIC_NONE = 0,
  ANTIC_SQUASH,    // duck down before popping up
  ANTIC_STRETCH,   // rise up before sinking
  ANTIC_LOOKAWAY,  // glance the other way first
  ANTIC_SQUINT,    // narrow the eyes before opening into a smile
};

// Per-expression data. Eye shapes follow EyeParam order in the 40x40
// design space, with slopes stored x100: {ox, oy, h, w, slope_top,
// slope_bottom, radius_top, radius_bottom, bend, fold, shine}; missing
// trailing values are 0. The right eye is mirrored when drawn.
struct ExprInfo {
  int8_t right[kEyeParams];
  int8_t left[kEyeParams];
  uint8_t antic;
  int8_t valence;  // -1 / 0 / +1; crossing signs uses a head turn in AUTO
  int8_t lean;     // head moves toward (+) or away from (-) the viewer
};

// Eyes used by effects (not public expressions).
constexpr int kUwuPreset = EXPR_COUNT;
constexpr int kXdPreset = EXPR_COUNT + 1;
constexpr int kDizzyPreset = EXPR_COUNT + 2;  // small hub inside the spiral
constexpr int kCryPreset = EXPR_COUNT + 3;    // sad eyes, glossy with tears

const ExprInfo kExpr[EXPR_COUNT + 4] = {
    /* NORMAL      */ {{0, 0, 40, 40, 0, 0, 8, 8}, {0, 0, 40, 40, 0, 0, 8, 8}, ANTIC_NONE, 0, 0},
    /* ANGRY       */ {{-3, 0, 24, 40, 30, 0, 4, 10}, {-3, 0, 24, 40, 30, 0, 4, 10}, ANTIC_SQUASH, -1, 3},
    /* GLEE        */ {{0, -2, 16, 40, 0, 0, 8, 4, 3}, {0, -2, 16, 40, 0, 0, 8, 4, 3}, ANTIC_SQUINT, 1, 4},
    /* HAPPY       */ {{0, -1, 26, 40, 0, 0, 8, 6, 3}, {0, -1, 26, 40, 0, 0, 8, 6, 3}, ANTIC_SQUINT, 1, 2},
    /* SAD         */ {{0, 0, 22, 40, -40, 0, 2, 10}, {0, 0, 22, 40, -40, 0, 2, 10}, ANTIC_STRETCH, -1, -4},
    /* WORRIED     */ {{-1, 0, 30, 40, -20, 0, 8, 8}, {-1, 0, 24, 40, -10, 0, 8, 8}, ANTIC_STRETCH, -1, -3},
    /* FOCUSED     */ {{0, 1, 16, 40, 20, 0, 4, 4}, {0, 1, 16, 40, 20, 0, 4, 4}, ANTIC_SQUINT, 0, 2},
    /* ANNOYED     */ {{0, -1, 10, 40, 0, 0, 2, 4}, {0, 0, 16, 40, 0, 0, 4, 6}, ANTIC_LOOKAWAY, -1, -2},
    /* SURPRISED   */ {{-2, 0, 45, 45, 0, 0, 16, 16}, {-2, 0, 45, 45, 0, 0, 16, 16}, ANTIC_SQUASH, 0, 5},
    /* SKEPTIC     */ {{0, -4, 22, 40, 30, 0, 2, 8}, {0, 0, 30, 40, 0, 0, 8, 8}, ANTIC_LOOKAWAY, 0, 0},
    /* FRUSTRATED  */ {{3, -4, 14, 40, 0, 0, 2, 6}, {3, -4, 14, 40, 0, 0, 2, 6}, ANTIC_SQUASH, -1, 0},
    /* UNIMPRESSED */ {{3, -2, 24, 40, 0, 0, 2, 8}, {3, 0, 18, 40, 0, 0, 2, 6}, ANTIC_LOOKAWAY, 0, -2},
    /* SLEEPY      */ {{0, -2, 10, 35, -10, -10, 4, 4}, {0, -2, 10, 35, -10, -10, 4, 4}, ANTIC_STRETCH, 0, -5},
    /* SUSPICIOUS  */ {{0, -2, 16, 40, 20, 0, 4, 4}, {0, 0, 22, 40, 0, 0, 6, 4}, ANTIC_LOOKAWAY, 0, 2},
    /* SQUINT      */ {{4, 0, 16, 26, 0, 0, 4, 4}, {-4, -2, 24, 35, 0, 0, 6, 6}, ANTIC_SQUINT, 0, 0},
    /* FURIOUS     */ {{-2, 0, 26, 40, 40, 0, 2, 8}, {-2, 0, 26, 40, 40, 0, 2, 8}, ANTIC_SQUASH, -1, 6},
    /* SCARED      */ {{-3, 0, 36, 40, -20, 0, 10, 8}, {-3, 0, 36, 40, -20, 0, 10, 8}, ANTIC_SQUASH, -1, -8},
    /* AWE         */ {{2, -3, 40, 48, -10, 10, 12, 12}, {2, -3, 40, 48, -10, 10, 12, 12}, ANTIC_SQUASH, 1, 6},
    /* JOY         */ {{0, -3, 9, 38, 0, 0, 5, 5, 11}, {0, -3, 9, 38, 0, 0, 5, 5, 11}, ANTIC_SQUINT, 1, 4},
    /* SERENE      */ {{0, 3, 7, 36, 0, 0, 4, 4, -8}, {0, 3, 7, 36, 0, 0, 4, 4, -8}, ANTIC_NONE, 0, -2},
    /* SQUEEZE     */ {{-6, 0, 30, 8, 0, 0, 4, 4, 0, 13}, {-6, 0, 30, 8, 0, 0, 4, 4, 0, 13}, ANTIC_SQUASH, 0, 3},
    /* BLANK       */ {{0, 0, 12, 12, 0, 0, 6, 6}, {0, 0, 12, 12, 0, 0, 6, 6}, ANTIC_STRETCH, 0, -3},
    /* SPARKLE     */ {{0, -2, 44, 40, 0, 0, 16, 12, 0, 0, 4}, {0, -2, 44, 40, 0, 0, 16, 12, 0, 0, 4}, ANTIC_SQUASH, 1, 5},
    /* (uwu eyes)  */ {{0, -6, 11, 32, 0, 0, 5, 5, -12}, {0, -6, 11, 32, 0, 0, 5, 5, -12}, ANTIC_NONE, 1, 2},
    /* (xd eyes)   */ {{-5, 0, 32, 12, 0, 0, 6, 6, 0, 16}, {-5, 0, 32, 12, 0, 0, 6, 6, 0, 16}, ANTIC_SQUASH, 1, 4},
    /* (dizzy hub) */ {{0, 0, 7, 7, 0, 0, 4, 4}, {0, 0, 7, 7, 0, 0, 4, 4}, ANTIC_NONE, 0, 0},
    /* (cry eyes)  */ {{0, 1, 24, 40, -40, 0, 2, 10, 0, 0, 4}, {0, 1, 24, 40, -40, 0, 2, 10, 0, 0, 4}, ANTIC_STRETCH, -1, -4},
};

EyeShape toShape(const int8_t* v) {
  EyeShape s;
  for (int i = 0; i < kEyeParams; ++i) s.p[i] = v[i];
  s.p[kSt] = v[kSt] / 100.0f;
  s.p[kSb] = v[kSb] / 100.0f;
  return s;
}

TransitionStyle autoStyle(Expression from, Expression to) {
  if (to == EXPR_SLEEPY || from == EXPR_SLEEPY) return TransitionStyle::kWipe;
  if (kExpr[from].valence * kExpr[to].valence < 0) return TransitionStyle::kTurn;
  // Side-eye expressions (the ones with a look-away wind-up) slide in.
  return kExpr[to].antic == ANTIC_LOOKAWAY ? TransitionStyle::kSlide : TransitionStyle::kMorph;
}

constexpr float kAnticDur = 0.11f;
constexpr float kMorphDur = 0.45f;
constexpr float kWipeCloseDur = 0.09f;
constexpr float kWipeOpenDur = 0.45f;
constexpr float kTurnOutMax = 0.24f;
constexpr float kTurnBackDur = 0.75f;
constexpr float kSlideDur = 0.34f;

// NaN comes out as lo.
float clampf(float v, float lo, float hi) { return v > lo ? (v < hi ? v : hi) : lo; }

float easeOutBack(float t) {
  const float c1 = 0.9f;
  const float c3 = c1 + 1.0f;
  const float u = t - 1.0f;
  return 1.0f + c3 * u * u * u + c1 * u * u;
}

// Unit heart outline, 32 points of the classic parametric heart
// x = 16 sin^3 t, y = -(13 cos t - 5 cos 2t - 2 cos 3t - cos 4t).
const Vec2 kHeart[32] = {
    {0.0f, -5.0f}, {0.118802927f, -5.76076508f}, {0.896683216f, -7.70953226f}, {2.74370193f, -9.99297523f},
    {5.65685368f, -11.6066017f}, {9.19727516f, -11.8045073f}, {12.6172876f, -10.3581781f}, {15.0953026f, -7.55960417f},
    {16.0f, -3.99999952f}, {15.0953007f, -0.264976442f}, {12.6172876f, 3.28711176f}, {9.19727135f, 6.56346273f},
    {5.65685368f, 9.60660172f}, {2.74370098f, 12.4055977f}, {0.896682024f, 14.7806034f}, {0.118802913f, 16.4137745f},
    {0.0f, 17.0f}, {-0.11880324f, 16.4137745f}, {-0.896682978f, 14.7805996f}, {-2.74370265f, 12.4055958f},
    {-5.65685701f, 9.60659981f}, {-9.19727993f, 6.5634551f}, {-12.6172943f, 3.28710461f}, {-15.0953007f, -0.264976025f},
    {-16.0f, -4.0f}, {-15.0953007f, -7.5596056f}, {-12.6172848f, -10.35818f}, {-9.19727039f, -11.8045082f},
    {-5.65684843f, -11.6065998f}, {-2.74370265f, -9.99297714f}, {-0.896682978f, -7.70953226f}, {-0.118802771f, -5.76076412f},
};

}  // namespace

void MochiEyesEngine::Eased::step(float speed, float dt) {
  if (cur == tgt) return;  // soft-float exp is slow, and most values sit still
  cur = cur + (tgt - cur) * (1.0f - std::exp(-speed * dt));
}

void MochiEyesEngine::Timed::step(float dt) {
  if (remaining > 0.0f) {
    remaining -= dt;
  } else if (intensity > 0.0f) {
    intensity = std::max(0.0f, intensity - dt * 3.0f);
  }
}

MochiEyesEngine::MochiEyesEngine(DisplayBackend& display) : display_(display) {
  open_.set(1.0f);
  openL_.set(1.0f);
  openR_.set(1.0f);
  squish_.set(1.0f);
  applyTargets();
  leftShape_.snap(leftTarget_);
  rightShape_.snap(rightTarget_);
  faceSX_.snap(1.0f);
  faceSY_.snap(1.0f);
  dirOpen_.snap(1.0f);
  mouthPop_.snap(1.0f);
  for (int i = 0; i < 3; i++) {
    sweatX_[i] = std::rand() % screenW_;
    sweatY_[i] = std::rand() % 20;
    sweatSize_[i] = 2;
  }
}

void MochiEyesEngine::begin() {
  screenW_ = display_.width();
  screenH_ = display_.height();
  display_.clear();
  display_.send_buffer();
  open_.cur = 0.0f;
  open_.tgt = 1.0f;
  openL_.cur = 1.0f;
  openR_.cur = 1.0f;
  time_ = 0.0f;
}

void MochiEyesEngine::update(uint32_t now_ms) {
  if (lastFrameMs_ != 0 && now_ms - lastFrameMs_ < 20) return;
  float dt = lastFrameMs_ == 0 ? 0.02f : (now_ms - lastFrameMs_) / 1000.0f;
  if (dt > 0.1f) dt = 0.1f;  // avoid animation explosions after a stall
  lastFrameMs_ = now_ms;
  time_ += dt;

#ifdef ESP_PLATFORM
  const int64_t render_start_us = esp_timer_get_time();
#endif

  processPending();
  updateTimers(dt);
  updateDirector(dt);
  updateParams(dt);
  updatePose(dt);

  display_.clear();
  canvas_.bind(display_.buffer(), screenW_, screenH_);
  if (dout_.drawOld) renderFace(oldFace_, dout_.slideOld, false);
  renderFace(currentFace(), dout_.slideNew, true);

  drawSweat();
  drawLoveOverlay();
  drawTears();
  drawSleepOverlay();

#ifdef ESP_PLATFORM
  const uint32_t us = static_cast<uint32_t>(esp_timer_get_time() - render_start_us);
  perfSumUs_ += us;
  perfMaxUs_ = std::max(perfMaxUs_, us);
  perfFrames_++;
  if (now_ms - perfLastLogMs_ >= 5000) {
    perfLastAvgUs_ = perfSumUs_ / perfFrames_;
    perfLastMaxUs_ = perfMaxUs_;
    ESP_LOGD("pipo_eyes", "render avg %lu us, max %lu us over %lu frames",
             static_cast<unsigned long>(perfLastAvgUs_), static_cast<unsigned long>(perfMaxUs_),
             static_cast<unsigned long>(perfFrames_));
    perfSumUs_ = perfMaxUs_ = perfFrames_ = 0;
    perfLastLogMs_ = now_ms;
  }
#endif

  display_.send_buffer();
}

void MochiEyesEngine::updateParams(float dt) {
  open_.step(openSpeed_, dt);
  openL_.step(openSpeed_, dt);
  openR_.step(openSpeed_, dt);
  squish_.step(squishSpeed_, dt);
  gazeX_.step(gazeSpeed_, dt);
  gazeY_.step(gazeSpeed_, dt);
  love_.step(5.0f, dt);
  mouthOpen_.step(15.0f, dt);
  heart_.step(8.0f, dt);
  for (Eased* e : {&knocked_, &sweat_, &curious_, &uwu_, &xd_, &cry_}) e->step(4.0f, dt);
  sleep_.step(3.0f, dt);
  if (sleep_.cur > 0.1f) sleepPhase_ += dt;

  // An effect taking over (or releasing) the eyes morphs with a pop.
  if (shownPreset() != shownPreset_) {
    applyTargets();
    faceSY_.v += 1.6f;
    faceSX_.v -= 1.0f;
  }
  // Eye shapes spring toward their targets: under-damped, so a new
  // expression overshoots slightly and settles (squash & stretch morph).
  leftShape_.step(leftTarget_, 16.0f, 0.68f, dt);
  rightShape_.step(rightTarget_, 16.0f, 0.68f, dt);

  faceSX_.step(dout_.scaleX, dout_.scaleOmega, dout_.scaleZeta, dt);
  faceSY_.step(dout_.scaleY, dout_.scaleOmega, dout_.scaleZeta, dt);
  dirOpen_.step(dout_.open, dout_.openOmega, dout_.openZeta, dt);
  mouthPop_.step(1.0f, 22.0f, 0.5f, dt);
}

void MochiEyesEngine::updateTimers(float dt) {
  if (love_.tgt > 0.5f) heartPulse_ += dt * 10.0f;
  updateMouthPose(dt);
  updateTears(dt);

  confused_.step(dt);
  if (confused_.intensity > 0.1f) {
    confused_.phase += dt * 50.0f;
    hFlicker_ = std::sin(confused_.phase) * 8.0f * confused_.intensity;
  } else {
    hFlicker_ = 0.0f;
  }

  // Laugh closes the mouth when it has faded.
  const bool laugh_fading = laugh_.remaining <= 0.0f && laugh_.intensity > 0.0f;
  laugh_.step(dt);
  if (laugh_fading && laugh_.intensity <= 0.1f) laugh_.intensity = 0.0f;
  if (laugh_.intensity > 0.1f) {
    laugh_.phase += dt;
    vFlicker_ = std::sin(laugh_.phase * 20.0f) * 2.0f * laugh_.intensity;
  } else {
    vFlicker_ = 0.0f;
  }

  if (knocked_.cur > 0.1f) spiral_ += dt * 8.0f;

  updateBlink(dt);

  if (idle_) {
    idleCooldown_ -= dt;
    if (idleCooldown_ <= 0) {
      gazeX_.tgt = (static_cast<float>(std::rand() % 200) - 100.0f) / 100.0f;
      gazeY_.tgt = (static_cast<float>(std::rand() % 200) - 100.0f) / 100.0f;
      idleCooldown_ = idleInterval_ + (static_cast<float>(std::rand() % 100) / 100.0f) * idleVariation_;
    }
  }

  if (breathing_) {
    breathPhase_ += dt * breathSpeed_ * 6.28318f;
    squish_.tgt = 1.0f + std::sin(breathPhase_) * breathIntensity_;
  }

  if (curious_.cur > 0.01f) {
    // Look side to side, squinting a little toward the extremes.
    curiousPhase_ += dt * 1.5f;
    gazeX_.tgt = std::sin(curiousPhase_) * curious_.cur;
    gazeY_.tgt = 0.0f;
    const float squint = 1.0f - (std::fabs(gazeX_.tgt) * 0.15f * curious_.cur);
    squish_.tgt = breathing_ ? squish_.tgt * squint : squint;
  } else if (!breathing_) {
    squish_.tgt = 1.0f;
  }
}

void MochiEyesEngine::updateBlink(float dt) {
  // No blinks mid-transition: they read as a glitch rather than a blink.
  if (!autoBlink_ || knocked_.cur >= 0.5f || trans_.active) return;
  blinkCooldown_ -= dt;
  if (blinkCooldown_ > 0) return;

  // 60% plain blink, then slow, fast, half and uneven blinks.
  const int roll = std::rand() % 100;
  const int type = roll < 60 ? 0 : roll < 75 ? 1 : roll < 85 ? 2 : roll < 95 ? 3 : 4;
  static const float kFrom[4] = {0.0f, 0.0f, 0.0f, 0.3f};
  static const float kSpeed[4] = {0.0f, 6.0f, 18.0f, 14.0f};  // 0 = keep
  if (type < 4) {
    if (kSpeed[type] > 0.0f) openSpeed_ = kSpeed[type];
    open_.cur = kFrom[type];
  } else {
    const bool left_first = (std::rand() % 2) == 0;
    (left_first ? openL_ : openR_).cur = 0.0f;
    (left_first ? openR_ : openL_).cur = 0.3f;
    openL_.tgt = openR_.tgt = 1.0f;
    open_.cur = 0.0f;
  }
  open_.tgt = 1.0f;

  const float variation = (static_cast<float>(std::rand() % 200) - 50.0f) / 100.0f;
  blinkCooldown_ = std::max(1.0f, blinkInterval_ + variation * blinkVariation_);
}

// ---------------------------------------------------------------------------
// Transition director
// ---------------------------------------------------------------------------
// Effects that take over the eyes (and their priority).
int MochiEyesEngine::shownPreset() const {
  if (knocked_.tgt > 0.5f) return kDizzyPreset;
  if (xd_.tgt > 0.5f) return kXdPreset;
  if (uwu_.tgt > 0.5f) return kUwuPreset;
  if (cry_.tgt > 0.5f) return kCryPreset;
  if (laugh_.intensity > 0.1f) return EXPR_JOY;
  return expr_;
}

void MochiEyesEngine::applyTargets() {
  shownPreset_ = shownPreset();
  leftTarget_ = toShape(kExpr[shownPreset_].left);
  rightTarget_ = toShape(kExpr[shownPreset_].right);
}

void MochiEyesEngine::processPending() {
  if (!pendingDirty_) return;
  pendingDirty_ = false;

  const auto commit = [this](bool popMouth) {
    expr_ = pendingExpr_;
    applyTargets();
    if (popMouth) {
      mouth_ = static_cast<MouthShape>(pendingMouth_);
      mouthPop_.snap(0.25f);
    }
  };

  if (instantCommit_) {
    // Used by sleep: no wind-up, no turn, just morph straight there.
    instantCommit_ = false;
    trans_ = Transition{};
    commit(pendingMouth_ != mouth_);
    return;
  }

  const bool heading_to_pending = trans_.active && !trans_.swapped;
  const Expression heading = heading_to_pending ? trans_.to : expr_;
  const int8_t heading_mouth =
      (heading_to_pending && trans_.mouthChange) ? trans_.mouthTo : static_cast<int8_t>(mouth_);
  const bool expr_change = pendingExpr_ != heading;
  const bool mouth_change = pendingMouth_ != heading_mouth;
  if (!expr_change && !mouth_change) return;

  if (heading_to_pending) {
    // Still winding up: retarget the running transition.
    trans_.to = pendingExpr_;
    trans_.mouthTo = pendingMouth_;
    trans_.mouthChange = pendingMouth_ != mouth_;
  } else if (!expr_change) {
    // Mouth-only change: pop the new mouth in.
    mouth_ = static_cast<MouthShape>(pendingMouth_);
    mouthPop_.snap(0.25f);
  } else if (trans_.active) {
    // A transition is settling; morph straight to the newer target.
    commit(mouth_change);
  } else {
    startTransition(mouth_change);
  }
}

void MochiEyesEngine::startTransition(bool mouthChange) {
  trans_ = Transition{};
  trans_.active = true;
  trans_.to = pendingExpr_;
  trans_.mouthTo = pendingMouth_;
  trans_.mouthChange = mouthChange;

  TransitionStyle style = style_;
  if (style == TransitionStyle::kAuto) style = autoStyle(expr_, trans_.to);
  trans_.style = style;

  if (style == TransitionStyle::kSlide) {
    trans_.dir = (slideCounter_++ & 1) ? 1 : -1;
  } else if (gazeX_.cur > 0.1f) {
    trans_.dir = 1;
  } else if (gazeX_.cur < -0.1f) {
    trans_.dir = -1;
  } else {
    trans_.dir = (std::rand() & 1) ? 1 : -1;
  }

  // The turn has its own wind-up (a small counter-turn); the slide is
  // motion enough on its own.
  const bool turn = style == TransitionStyle::kTurn;
  const bool own_motion = turn || style == TransitionStyle::kSlide;
  trans_.antic = own_motion ? static_cast<uint8_t>(ANTIC_NONE) : kExpr[trans_.to].antic;
  trans_.anticDur = (trans_.antic != ANTIC_NONE || turn) ? kAnticDur : 0.0f;
}

void MochiEyesEngine::swapNow(bool snapShapes, bool popMouth) {
  expr_ = trans_.to;
  applyTargets();
  if (snapShapes) {
    leftShape_.snap(leftTarget_);
    rightShape_.snap(rightTarget_);
  }
  if (trans_.mouthChange) {
    mouth_ = static_cast<MouthShape>(trans_.mouthTo);
    if (popMouth) mouthPop_.snap(0.25f);
  }
  trans_.swapped = true;
  trans_.swapT = trans_.t;
}

void MochiEyesEngine::updateDirector(float dt) {
  dout_ = DirectorOut{};
  if (!trans_.active) return;

  trans_.t += dt;
  const float t = trans_.t;

  if (t < trans_.anticDur) {
    switch (trans_.antic) {
      case ANTIC_SQUASH:
      case ANTIC_STRETCH: {
        const bool squash = trans_.antic == ANTIC_SQUASH;
        dout_.scaleX = squash ? 1.14f : 0.90f;
        dout_.scaleY = squash ? 0.80f : 1.14f;
        dout_.scaleOmega = 32.0f;
        dout_.scaleZeta = 0.7f;
        break;
      }
      case ANTIC_LOOKAWAY:
        dout_.yawOffset = -trans_.dir * 18.0f;
        dout_.yawOmega = 30.0f;
        dout_.yawZeta = 0.8f;
        dout_.slideNew = -trans_.dir * 3.0f;
        break;
      case ANTIC_SQUINT:
        dout_.open = 0.55f;
        dout_.openOmega = 40.0f;
        dout_.openZeta = 1.0f;
        break;
      default:
        break;
    }
    if (trans_.style == TransitionStyle::kTurn) {
      dout_.yawOffset = -trans_.dir * 14.0f;
      dout_.yawOmega = 30.0f;
      dout_.yawZeta = 0.8f;
    }
    return;
  }

  const float u = t - trans_.anticDur;
  const float since_swap = trans_.swapped ? t - trans_.swapT : 0.0f;

  switch (trans_.style) {
    case TransitionStyle::kWipe:
      if (!trans_.swapped) {
        dout_.open = 0.0f;
        dout_.openOmega = 55.0f;
        dout_.openZeta = 1.0f;
        if (u >= kWipeCloseDur || dirOpen_.x < 0.06f) {
          swapNow(true, false);
          faceSY_.v += 2.5f;
          faceSX_.v -= 1.2f;
        }
      } else {
        dout_.openOmega = 24.0f;
        dout_.openZeta = 0.55f;
        if (since_swap > kWipeOpenDur) trans_.active = false;
      }
      break;

    case TransitionStyle::kTurn:
      if (!trans_.swapped) {
        dout_.yawOffset = trans_.dir * 88.0f;
        dout_.yawOmega = 26.0f;
        dout_.yawZeta = 0.9f;
        dout_.scaleY = 1.06f;
        dout_.scaleOmega = 30.0f;
        dout_.scaleZeta = 0.8f;
        if (std::fabs(yaw_.x) > 72.0f || u > kTurnOutMax) {
          swapNow(true, false);
          // Keep spinning so the new face comes round, but shed most of the
          // speed or it carries past the front and wobbles.
          yaw_.x = -yaw_.x;
          yaw_.v *= 0.35f;
          // Head for the front from this frame on, not the far side.
          dout_.yawOffset = 0.0f;
          dout_.yawOmega = 12.0f;
          dout_.yawZeta = 0.8f;
          dout_.scaleY = 1.0f;
        }
      } else {
        dout_.yawOmega = 12.0f;
        dout_.yawZeta = 0.8f;
        if (since_swap > kTurnBackDur) trans_.active = false;
      }
      break;

    case TransitionStyle::kSlide: {
      if (!trans_.swapped) {
        oldFace_ = currentFace();
        swapNow(true, false);
      }
      const float p = clampf(since_swap / kSlideDur, 0.0f, 1.0f);
      const float w = static_cast<float>(screenW_);
      // Old and new faces move together like a carousel strip.
      dout_.slideNew = trans_.dir * w * (1.0f - easeOutBack(p));
      dout_.slideOld = dout_.slideNew - trans_.dir * w;
      dout_.drawOld = p < 1.0f;
      // Motion stretch along the direction of travel.
      const float s = std::sin(3.14159265f * p);
      dout_.scaleX = 1.0f + 0.18f * s;
      dout_.scaleY = 1.0f - 0.12f * s;
      dout_.scaleOmega = 40.0f;
      dout_.scaleZeta = 0.9f;
      if (p >= 1.0f) trans_.active = false;
      break;
    }

    default:  // morph
      if (!trans_.swapped) {
        swapNow(false, true);
        faceSY_.v += 1.6f;  // stretch pop as the new shape lands
        faceSX_.v -= 1.0f;
      }
      if (since_swap > kMorphDur) trans_.active = false;
      break;
  }
}

// ---------------------------------------------------------------------------
// Head pose
// ---------------------------------------------------------------------------
void MochiEyesEngine::updatePose(float dt) {
  const float d = depth_;

  // Slow layered sines so the head never sits perfectly still.
  const float drift_yaw = (std::sin(time_ * 0.37f) * 3.0f + std::sin(time_ * 0.13f + 1.0f) * 2.0f) * d;
  const float drift_pitch = std::sin(time_ * 0.29f + 2.0f) * 2.0f * d;
  const float drift_roll = std::sin(time_ * 0.21f + 0.5f) * 1.5f * d;

  // The head follows part of the gaze; the eyes cover the rest.
  const float yaw_t = gazeX_.cur * 44.0f * d + drift_yaw + manualYaw_ + dout_.yawOffset;
  float pitch_t = -gazeY_.cur * 22.0f * d + drift_pitch + manualPitch_ + imuPitch_ * 0.4f * d;
  float roll_t = drift_roll + manualRoll_ + imuRoll_ * 0.4f * d;

  // Dizzy and confused wobble the head; laughing bobs it; sleep nods off.
  if (confused_.intensity > 0.05f) {
    roll_t += std::sin(confused_.phase * 0.25f) * 7.0f * confused_.intensity * d;
  }
  if (knocked_.cur > 0.05f) roll_t += std::sin(spiral_ * 0.5f) * 9.0f * knocked_.cur * d;
  // uwu sways side to side; xd shakes with laughter.
  roll_t += std::sin(time_ * 3.0f) * 5.0f * uwu_.cur * d;
  pitch_t += std::sin(time_ * 17.0f) * 5.0f * xd_.cur * d;
  if (laugh_.intensity > 0.05f) {
    pitch_t += std::sin(laugh_.phase * 20.0f) * 5.0f * laugh_.intensity * d;
  }
  pitch_t -= 10.0f * sleep_.cur * d;
  // Sobs hitch the head; talking nods it a little with each syllable.
  if (cry_.cur > 0.05f) {
    const float sob = std::pow(std::max(0.0f, std::sin(sobPhase_)), 6.0f);
    pitch_t += 6.0f * sob * cry_.cur * d;
  }
  if (posed_) pitch_t += mp_.open.x * 0.5f * d;

  const float z_t = (kExpr[expr_].lean + love_.cur * 6.0f) * d;

  yaw_.step(yaw_t, dout_.yawOmega, dout_.yawZeta, dt);
  pitch_.step(pitch_t, 16.0f, 0.7f, dt);
  roll_.step(roll_t, 14.0f, 0.6f, dt);
  z_.step(z_t, 9.0f, 0.6f, dt);

  pose_.yaw = yaw_.x;
  pose_.pitch = pitch_.x;
  pose_.roll = roll_.x;
  pose_.z = z_.x;

  const float max_gaze_x = (screenW_ - eyeW_ * 2 - spacing_) / 2.0f;
  const float max_gaze_y = (screenH_ - eyeH_) / 2.0f;
  const float translate = 1.0f - 0.35f * d;
  pose_.tx = gazeX_.cur * max_gaze_x * translate + hFlicker_;
  pose_.ty = gazeY_.cur * max_gaze_y * translate + vFlicker_ + std::fabs(std::sin(time_ * 8.5f)) * -1.5f * xd_.cur;
  pose_.sx = faceSX_.x;
  pose_.sy = faceSY_.x;
}

// ---------------------------------------------------------------------------
// Face rendering
// ---------------------------------------------------------------------------
FaceState MochiEyesEngine::currentFace() const {
  FaceState f;
  f.left = leftShape_.value();
  f.right = rightShape_.value();
  const float lid = std::max(0.0f, dirOpen_.x);
  f.openL = open_.cur * openL_.cur * lid;
  f.openR = open_.cur * openR_.cur * lid;
  f.squish = squish_.cur;
  // Effects override the mouth: dizzy "o", xd "D", uwu "w".
  f.mouth = knocked_.cur > 0.5f ? MOUTH_OOO : xd_.tgt > 0.5f ? MOUTH_D : uwu_.tgt > 0.5f ? MOUTH_W : mouth_;
  f.mouthOpen = mouthOpen_.cur;
  f.mouthPop = mouthPop_.x;
  f.cyclops = cyclops_;
  f.dizzy = knocked_.cur;
  f.spin = spiral_;
  f.posed = posed_;
  f.pose.width = mouthW_ * mp_.width.x;
  f.pose.open = std::max(0.0f, mp_.open.x);
  f.pose.curve = mp_.curve.x;
  f.pose.round = clampf(mp_.round.x, 0.0f, 1.0f);
  f.pose.tilt = mp_.tilt.x;
  f.pose.wave = mouthWave_;
  f.pose.phase = mouthPhase_;
  f.pose.dx = mp_.dx.x;
  return f;
}

void MochiEyesEngine::fillCopy(const Path& src, Fill mode, float z) {
  path_ = src;
  fillPath(mode, z);
}

void MochiEyesEngine::fillPath(Fill mode, float z) {
  proj_.project_path(path_, z);
  canvas_.fill(path_, mode);
}

float MochiEyesEngine::eyeCenterY() const {
  const int16_t base_y = (screenH_ - eyeH_) / 2;
  return base_y + eyeH_ * 0.5f - screenH_ * 0.5f;
}

float MochiEyesEngine::mouthAnchorY(const FaceState& face) const {
  // Anchored to the eye height without blinks, so the mouth does not bob
  // every time the eyes close.
  // Eyes cupped downward (negative bend) reach lower.
  const float scale_y = (eyeH_ / 40.0f) * face.squish;
  // Cupped eyes lifted to stay centred (uwu) reach less low.
  const auto extent = [&](const EyeShape& e) {
    const float cup = std::max(0.0f, -e[kBend]);
    const float lift = std::min(0.0f, e[kOy]) * std::min(1.0f, cup * 0.25f);
    return (e[kH] + 2.0f * (cup + lift)) * scale_y;
  };
  const float lh = extent(face.left);
  const float rh = face.cyclops ? 0.0f : extent(face.right);
  const float spiral = 2.0f * spiralRadius() * face.dizzy;
  return eyeCenterY() + std::max({lh, rh, spiral}) * 0.5f + 4.0f;
}

void MochiEyesEngine::renderFace(const FaceState& face, float offsetX, bool primary) {
  HeadPose pose = pose_;
  pose.tx += offsetX;
  proj_.setup(pose, screenW_ * 0.5f, screenH_ * 0.5f);

  const float scale_x = eyeW_ / 40.0f;
  const float scale_y = (eyeH_ / 40.0f) * face.squish;
  const float radius_scale = std::min(scale_x, scale_y);

  // Design-space shape -> pixels. The right eye mirrors the preset.
  EyeShape eyes[2];
  for (int i = 0; i < 2; ++i) {
    const EyeShape& s = i ? face.right : face.left;
    const float open = i ? face.openR : face.openL;
    const float mirror = i ? -1.0f : 1.0f;
    EyeShape& o = eyes[i];
    o.p[kW] = s[kW] * scale_x;
    o.p[kH] = std::max(1.0f, s[kH] * scale_y * open);
    o.p[kOx] = s[kOx] * scale_x * mirror;
    o.p[kOy] = s[kOy] * scale_y;
    o.p[kSt] = s[kSt] * mirror;
    o.p[kSb] = s[kSb] * mirror;
    o.p[kRt] = std::max(0.0f, s[kRt] * radius_scale);
    o.p[kRb] = std::max(0.0f, s[kRb] * radius_scale);
    o.p[kBend] = s[kBend] * scale_y;
    o.p[kFold] = s[kFold] * scale_x * mirror;
    o.p[kShine] = s[kShine] * scale_y * open;
  }

  const int16_t left_x = (screenW_ - (eyeW_ + spacing_ + eyeW_)) / 2;
  const float half_w = screenW_ * 0.5f;
  const float eye_cy = eyeCenterY();
  const float eye_cx[2] = {left_x + eyeW_ * 0.5f - half_w,
                           static_cast<int16_t>(left_x + eyeW_ + spacing_) + eyeW_ * 0.5f - half_w};

  // Side walls: when the head is turned, draw the eye slab's back faces so
  // each eye shows some thickness.
  const bool rim = eyeEdges_ != 0 && (std::fabs(pose_.yaw) > 3.0f || std::fabs(pose_.pitch) > 3.0f);
  const Fill rim_fill = eyeEdges_ == 2 ? Fill::kSolid : Fill::kDither50;
  const float rim_z = 3.0f + 9.0f * depth_;

  if (primary) drawDizzyStars(face, false);

  for (int i = 0; i < 2; ++i) {
    if (i == 1 && face.cyclops) continue;
    // Build the outline once; the side walls are projected copies of it.
    build_eye(local_, eyes[i], eye_cx[i], eye_cy);
    if (rim && canvas_.valid()) {
      fillCopy(local_, rim_fill, -rim_z);
      fillCopy(local_, rim_fill, -rim_z * 0.5f);
    }
    path_ = local_;
    if (primary) {
      float x0, y0, x1, y1;
      path_.bounds(x0, y0, x1, y1);
      eyeLocalX_[i] = eye_cx[i];
      eyeLocalBottom_[i] = y1;
    }
    fillPath(Fill::kSolid, 0.0f);

    if (face.dizzy > 0.05f) {
      // Spinning spiral, mirrored on the right eye, with its own side walls.
      const float r = spiralRadius() * face.dizzy;
      const float dir = i ? -1.0f : 1.0f;
      const float angle = i ? 3.14159265f - face.spin : face.spin;
      local_.clear();
      add_spiral(local_, eye_cx[i], eye_cy, r, angle, dir, 2.4f);
      if (rim && canvas_.valid()) fillCopy(local_, rim_fill, -rim_z * 0.6f);
      fillCopy(local_, Fill::kSolid, 0.0f);
    }

    if (primary) {
      float x0, y0, x1, y1;
      path_.bounds(x0, y0, x1, y1);
      eyeBox_[i] = Box{static_cast<int16_t>(std::floor(x0)), static_cast<int16_t>(std::floor(y0)),
                       static_cast<int16_t>(std::max(1.0f, std::ceil(x1) - std::floor(x0))),
                       static_cast<int16_t>(std::max(1.0f, std::ceil(y1) - std::floor(y0)))};
    }
    build_eye_shine(path_, eyes[i], eye_cx[i], eye_cy);
    if (path_.nc) fillPath(Fill::kClear, 0.0f);
  }

  if (primary) drawDizzyStars(face, true);

  if (primary) {
    if (face.cyclops) eyeBox_[1].w = eyeBox_[1].h = 0;
    boxRadius_ = static_cast<uint8_t>(std::max(2.0f, std::min(face.left[kRt], face.left[kRb]) * radius_scale));
  }

  // Mouth
  const float ay = mouthAnchorY(face);
  const Vec2 anchor = proj_.project(0.0f, ay);
  if (primary) {
    mouthBox_ = Box{static_cast<int16_t>(anchor.x - mouthW_ * 0.5f), static_cast<int16_t>(anchor.y), mouthW_,
                    static_cast<int16_t>(mouthH_ + static_cast<int16_t>(face.mouthOpen * 8) + 6)};
  }
  if (anchor.y > screenH_ - 8) return;

  if (face.posed) {
    build_mouth_pose(path_, face.pose, 0.0f, ay);
  } else {
    build_mouth(path_, face.mouth, mouthW_, face.mouthOpen, 0.0f, ay);
  }
  if (face.mouthPop < 0.999f || face.mouthPop > 1.001f) {
    // Squash the mouth vertically around its middle (and widen it a little
    // to keep the area) while it pops in.
    const float pop = std::max(0.05f, face.mouthPop);
    const float widen = 1.0f + (1.0f - pop) * 0.4f;
    const float mid = ay + 3.0f;
    for (int i = 0; i < path_.n; ++i) {
      path_.pts[i].x *= widen;
      path_.pts[i].y = mid + (path_.pts[i].y - mid) * pop;
    }
  }
  fillPath(Fill::kSolid, 0.0f);
}

// ---------------------------------------------------------------------------
// 2D overlays, anchored to the projected eye and mouth boxes
// ---------------------------------------------------------------------------
void MochiEyesEngine::fillRoundRect(int x, int y, int w, int h, int r, uint8_t color) {
  display_.set_color(color);
  display_.fill_round_rect(x, y, w, h, r);
}

void MochiEyesEngine::fillCircle(int x, int y, int r, uint8_t color) {
  display_.set_color(color);
  display_.fill_circle(x, y, r);
}

void MochiEyesEngine::drawLine(int x0, int y0, int x1, int y1) {
  display_.set_color(1);
  display_.draw_line(x0, y0, x1, y1);
}

void MochiEyesEngine::eraseEyes(int16_t pad) {
  display_.set_color(0);
  for (int i = 0; i < (cyclops_ ? 1 : 2); ++i) {
    const Box& b = eyeBox_[i];
    if (b.w + pad * 2 > 0 && b.h + pad * 2 > 0) display_.fill_box(b.x - pad, b.y - pad, b.w + pad * 2, b.h + pad * 2);
  }
}

void MochiEyesEngine::drawHeart(int16_t cx, int16_t cy, float scale) {
  if (scale < 0.1f || !canvas_.valid()) return;
  const float pulse = 1.0f + std::sin(heartPulse_) * 0.15f;
  const float s = std::max(0.65f, scale * pulse * 0.92f);
  const Vec2* h = kHeart;
  path_.clear();
  for (int i = 0; i < 32; ++i) path_.add(cx + 0.5f + h[i].x * s, cy + 0.5f + h[i].y * s + 2.0f * s);
  path_.close_contour();
  canvas_.fill(path_, Fill::kSolid);
}

// Heart eyes for love; blush for love and uwu.
void MochiEyesEngine::drawLoveOverlay() {
  const Box& l = eyeBox_[0];
  const Box& r = eyeBox_[1];
  if (love_.cur >= 0.1f) {
    if (heart_.cur >= 0.9f) eraseEyes(6);
    drawHeart(l.cx(), l.cy(), heart_.cur);
    if (!cyclops_) drawHeart(r.cx(), r.cy(), heart_.cur);
  }
  drawBlush(std::max(love_.cur, uwu_.cur));
}

// ---------------------------------------------------------------------------
// Animated mouth
// ---------------------------------------------------------------------------
namespace {
// Talking mouth shapes: open px, width scale, roundness, curve px.
struct Viseme {
  float open, width, round, curve;
};
const Viseme kVisemes[] = {
    {8.0f, 1.0f, 0.3f, 1.0f},    // A
    {4.5f, 1.15f, 0.0f, 2.0f},   // E
    {7.5f, 0.6f, 1.0f, 0.0f},    // O
    {3.5f, 0.45f, 1.0f, 0.0f},   // U
    {3.0f, 1.1f, 0.0f, 1.5f},    // I
    {0.0f, 0.85f, 0.0f, 0.5f},   // M (lips pressed)
};
constexpr int kVisemeCount = sizeof(kVisemes) / sizeof(kVisemes[0]);
}  // namespace

// Picks the pose targets for whichever mouth mode is running and springs the
// mouth toward them. With nothing running it springs back to a pose that
// matches the shape mouth, then hands back to it.
void MochiEyesEngine::updateMouthPose(float dt) {
  if (mouthAnimLeft_ > 0.0f) {
    mouthAnimLeft_ -= dt;
    if (mouthAnimLeft_ <= 0.0f) mouthAnim_ = 0;
  }
  const bool laughing = laugh_.intensity > 0.1f;
  const bool crying = cry_.tgt > 0.5f;
  const bool active = mouthAnim_ != 0 || laughing || crying;

  // Rest pose that lines up with the static mouth shapes.
  float rest_curve = 0.0f;
  if (mouth_ == MOUTH_SMILE) rest_curve = 5.0f;
  if (mouth_ == MOUTH_FROWN) rest_curve = -4.0f;

  if (active && !posed_) {
    posed_ = true;
    mp_.open.snap(0.0f);
    mp_.width.snap(1.0f);
    mp_.round.snap(0.0f);
    mp_.curve.snap(rest_curve);
    mp_.tilt.snap(0.0f);
    mp_.dx.snap(0.0f);
    mouthWave_ = 0.0f;
    visemeLeft_ = 0.0f;
  }
  if (!posed_) return;

  float open = 0.0f, width = 1.0f, round = 0.0f, curve = rest_curve, tilt = 0.0f, dx = 0.0f, wave = 0.0f;
  float omega = 30.0f, zeta = 0.6f;
  mouthBeat_ += dt;

  if (laughing) {
    // "Ha ha ha": a wide grin popping open on each beat.
    const float beat = (std::sin(laugh_.phase * 12.0f) + 1.0f) * 0.5f;
    open = (3.0f + 6.0f * beat) * laugh_.intensity;
    width = 1.1f;
    round = 0.2f;
    curve = 4.0f;
    omega = 40.0f;
  } else if (mouthAnim_ == 1) {
    // Talk: words of 2-5 syllables (90-160 ms each), with a short
    // lips-pressed pause between words.
    visemeLeft_ -= dt;
    if (visemeLeft_ <= 0.0f) {
      if (syllablesLeft_ <= 0 && viseme_ != kVisemeCount - 1) {
        viseme_ = kVisemeCount - 1;
        visemeLeft_ = 0.16f + (std::rand() % 15) / 100.0f;
        syllablesLeft_ = 2 + std::rand() % 4;
      } else {
        const int prev = viseme_;
        do viseme_ = std::rand() % (kVisemeCount - 1); while (viseme_ == prev);
        visemeLeft_ = 0.09f + (std::rand() % 8) / 100.0f;
        --syllablesLeft_;
      }
    }
    const Viseme& v = kVisemes[viseme_];
    open = v.open;
    width = v.width;
    round = v.round;
    curve = v.curve;
    omega = 38.0f;
    zeta = 0.55f;
  } else if (mouthAnim_ == 2) {
    // Chew: the jaw works up and down while the mouth grinds side to side.
    const float ph = mouthBeat_ * 13.0f;
    open = std::max(0.0f, std::sin(ph)) * 2.5f;
    width = 0.75f;
    curve = 1.0f;
    dx = std::sin(ph * 0.5f) * 2.5f;
    tilt = std::cos(ph * 0.5f) * 2.5f;
    omega = 45.0f;
    zeta = 0.7f;
  } else if (mouthAnim_ == 3) {
    // Wobble: a trembling, rippling line.
    wave = 1.6f;
    curve = -1.0f;
    width = 1.05f;
    mouthPhase_ += dt * 16.0f;
  } else if (crying) {
    // Trembling frown that opens into a wail with each sob.
    const float sob = std::pow(std::max(0.0f, std::sin(sobPhase_)), 6.0f);
    wave = 1.0f;
    curve = -4.0f;
    open = 5.0f * sob;
    round = 0.6f;
    width = 0.9f;
    mouthPhase_ += dt * 12.0f;
  }

  mouthWave_ += (wave - mouthWave_) * std::min(1.0f, dt * 10.0f);
  mp_.open.step(open, omega, zeta, dt);
  mp_.width.step(width, omega * 0.8f, 0.7f, dt);
  mp_.round.step(round, omega * 0.8f, 0.8f, dt);
  mp_.curve.step(curve, omega * 0.7f, 0.7f, dt);
  mp_.tilt.step(tilt, omega, 0.7f, dt);
  mp_.dx.step(dx, omega, 0.7f, dt);

  // Back at rest: hand over to the shape mouth.
  if (!active && mp_.open.x < 0.3f && mouthWave_ < 0.1f && std::fabs(mp_.width.x - 1.0f) < 0.05f &&
      std::fabs(mp_.curve.x - rest_curve) < 0.3f && std::fabs(mp_.dx.x) < 0.3f) {
    posed_ = false;
  }
}

// ---------------------------------------------------------------------------
// Tears
// ---------------------------------------------------------------------------
void MochiEyesEngine::updateTears(float dt) {
  if (cry_.cur < 0.05f) return;
  sobPhase_ += dt * 3.9f;  // a sob about every 1.6 s
  const float fall_limit = screenH_ * 0.5f + 6.0f;
  for (Tear& t : tears_) {
    if (t.wait > 0.0f) {
      t.wait -= dt;
    } else if (!t.falling) {
      t.grow += dt / 0.6f;  // swells at the lid
      if (t.grow >= 1.0f) {
        t.falling = true;
        t.y = 0.0f;
        t.v = 10.0f;
      }
    } else {
      t.v += 160.0f * dt;  // gravity, px/s^2
      t.y += t.v * dt;
      if (t.y > fall_limit) {
        t = Tear{};
        t.wait = 0.1f + (std::rand() % 40) / 100.0f;
      }
    }
  }
}

// Teardrops under the outer part of each eye, projected with the face so
// they follow its turn and tilt.
void MochiEyesEngine::drawTears() {
  if (cry_.cur < 0.3f || !canvas_.valid()) return;
  for (int i = 0; i < (cyclops_ ? 1 : 2); ++i) {
    const Tear& t = tears_[i];
    if (t.wait > 0.0f) continue;
    const float side = i ? 1.0f : -1.0f;
    const float x = eyeLocalX_[i] + side * eyeW_ * 0.28f;
    const float lid = eyeLocalBottom_[i] - 1.0f;
    path_.clear();
    if (!t.falling) {
      const float r = 1.0f + 1.8f * t.grow;
      add_teardrop(path_, x, lid + r, r, r * (1.0f + 0.6f * t.grow));
    } else {
      // Stretches as it speeds up.
      add_teardrop(path_, x, lid + 3.0f + t.y, 2.8f, 2.8f * (1.4f + t.v / 180.0f));
    }
    fillPath(Fill::kSolid, 0.0f);
  }
}

float MochiEyesEngine::spiralRadius() const { return std::min(eyeW_, eyeH_) * 0.46f; }

// Stars orbiting above the head while dizzy. The orbit is a flat ellipse
// seen from slightly above: stars behind the head are drawn first, smaller
// and dithered; stars in front are solid, bigger and drawn over the eyes.
void MochiEyesEngine::drawDizzyStars(const FaceState& face, bool front) {
  if (face.dizzy < 0.05f || !canvas_.valid()) return;
  const float orbit_x = (eyeW_ + spacing_) * 0.8f;
  const float orbit_y = eyeCenterY() - spiralRadius() - 6.0f;
  for (int k = 0; k < 3; ++k) {
    const float a = face.spin * 0.35f + k * 2.0943951f;
    const float depth = std::sin(a);
    if ((depth >= 0.0f) != front) continue;
    const float r = 4.6f * (1.0f + 0.3f * depth) * face.dizzy;
    path_.clear();
    add_star(path_, std::cos(a) * orbit_x, orbit_y + depth * 2.5f, r);
    fillPath(front ? Fill::kSolid : Fill::kDither75, depth * 10.0f);
  }
}

// Dithered cheeks under the outer half of each eye, projected with the face.
void MochiEyesEngine::drawBlush(float amount) {
  if (amount < 0.3f || !canvas_.valid()) return;
  const float limit = screenH_ * 0.5f - 4.0f;
  for (int i = 0; i < (cyclops_ ? 1 : 2); ++i) {
    const float side = i ? 1.0f : -1.0f;
    path_.clear();
    path_.ellipse(eyeLocalX_[i] + side * eyeW_ * 0.3f, std::min(eyeLocalBottom_[i] + 4.0f, limit), 6.0f * amount, 2.6f);
    fillPath(Fill::kDither50, 0.0f);
  }
}

void MochiEyesEngine::drawSweat() {
  if (sweat_.cur < 0.1f) return;
  for (int i = 0; i < 3; i++) {
    sweatY_[i] += 0.5f * sweat_.cur;
    if (sweatY_[i] > 20 + (std::rand() % 10)) {
      if (i == 0) {
        sweatX_[i] = std::rand() % 30;
      } else if (i == 1) {
        sweatX_[i] = 30 + (std::rand() % (screenW_ - 60));
      } else {
        sweatX_[i] = screenW_ - 30 + (std::rand() % 30);
      }
      sweatY_[i] = 2;
      sweatSize_[i] = 2;
    }
    sweatSize_[i] = std::max(1.0f, sweatSize_[i] + (sweatY_[i] < 15 ? 0.3f : -0.1f));
    const float size = sweatSize_[i] * sweat_.cur;
    if (size >= 1.0f) {
      fillRoundRect(static_cast<int16_t>(sweatX_[i]), static_cast<int16_t>(sweatY_[i]), static_cast<int16_t>(size),
                    static_cast<int16_t>(size * 1.5f), 3, 1);
    }
  }
}

void MochiEyesEngine::drawSleepOverlay() {
  if (sleep_.cur < 0.3f) return;
  // "Zzz" floats up from the top right of the right eye and loops.
  const int16_t base_x = eyeBox_[1].x + eyeBox_[1].w - 4;
  const int16_t drift = static_cast<int16_t>(sleepPhase_ * 12.0f);
  const int16_t y = eyeBox_[1].y - drift;
  if (drift > 30) {
    sleepPhase_ = 0.0f;
    return;
  }
  if (y > 0 && y < screenH_) {
    display_.set_color(1);
    display_.set_font_small();
    if (drift < 10) {
      display_.draw_text(base_x + 2, y, "z");
    } else if (drift < 20) {
      display_.draw_text(base_x, y, "Zz");
    } else {
      display_.draw_text(base_x - 2, y, "Zzz");
    }
  }
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------
void MochiEyesEngine::setExpression(Expression expr) {
  // Applied by the director on the next frame (see processPending).
  pendingExpr_ = expr < EXPR_COUNT ? expr : EXPR_NORMAL;
  pendingDirty_ = true;
}

void MochiEyesEngine::setMouthShape(MouthShape shape) {
  pendingMouth_ = shape;
  pendingDirty_ = true;
}

void MochiEyesEngine::set_mouth_type(int type) {
  setMouthShape(type >= 1 && type <= MOUTH_COUNT ? static_cast<MouthShape>(type - 1) : MOUTH_SMILE);
}

void MochiEyesEngine::set_mood(int mood) {
  static const Expression kMood[4] = {EXPR_NORMAL, EXPR_SLEEPY, EXPR_ANGRY, EXPR_HAPPY};
  reset_emotions();
  mouthOpen_.set(0.0f);
  setMouthShape(MOUTH_SMILE);
  setExpression(mood >= 0 && mood < 4 ? kMood[mood] : EXPR_NORMAL);
}

void MochiEyesEngine::setGaze(float x, float y) {
  gazeX_.tgt = clampf(x, -1.0f, 1.0f);
  gazeY_.tgt = clampf(y, -1.0f, 1.0f);
}

void MochiEyesEngine::set_gaze_manual(float x, float y) { setGaze(x, y); }

void MochiEyesEngine::set_position(int pos) {
  static const int8_t kDir[9][2] = {{0, 0},  {0, -1}, {1, -1}, {1, 0}, {1, 1},
                                    {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}};
  curious_.tgt = 0.0f;
  curiousPhase_ = 0.0f;
  const int i = pos >= 0 && pos <= 8 ? pos : 0;
  setGaze(kDir[i][0], kDir[i][1]);
}

void MochiEyesEngine::clearOverlays(bool all) {
  knocked_.set(0.0f);
  uwu_.set(0.0f);
  xd_.set(0.0f);
  love_.set(0.0f);
  cry_.set(0.0f);
  laugh_.intensity = 0.0f;
  hFlicker_ = vFlicker_ = 0.0f;
  if (!all) return;
  curious_.set(0.0f);
  sweat_.set(0.0f);
  sleep_.set(0.0f);
  curiousPhase_ = 0.0f;
  confused_ = Timed{};
  laugh_ = Timed{};
  gazeX_.tgt = gazeY_.tgt = 0.0f;
  mouthOpen_.tgt = 0.0f;
}

void MochiEyesEngine::reset_emotions() {
  clearOverlays(true);
  love_.tgt = heart_.tgt = 0.0f;
  open_.tgt = openL_.tgt = openR_.tgt = squish_.tgt = 1.0f;
  mouthOpen_.tgt = 0.0f;
  mouthAnimLeft_ = 0.0f;
  mouthAnim_ = 0;
  setExpression(EXPR_NORMAL);
}

void MochiEyesEngine::blink() {
  open_.tgt = 1.0f;
  open_.cur = 0.0f;
}

void MochiEyesEngine::wink(bool left) {
  Eased& closed = left ? openL_ : openR_;
  Eased& other = left ? openR_ : openL_;
  closed.cur = 0.0f;
  other.cur = 0.7f;
  closed.tgt = other.tgt = 1.0f;
  squish_.cur = 0.95f;
  squish_.tgt = 1.0f;
}

void MochiEyesEngine::startTimed(Timed& t, float seconds) {
  clearOverlays(true);
  t.remaining = seconds;
  t.intensity = 1.0f;
  t.phase = 0.0f;
}

void MochiEyesEngine::anim_love() {
  clearOverlays(true);
  love_.tgt = heart_.tgt = 1.0f;
  heartPulse_ = 0.0f;
}

void MochiEyesEngine::anim_cry() {
  clearOverlays(true);
  setExpression(EXPR_SAD);
  cry_.tgt = 1.0f;
  sobPhase_ = 0.0f;
  tears_[0] = Tear{};
  tears_[1] = Tear{};
  tears_[1].wait = 0.45f;  // the eyes take turns
}

void MochiEyesEngine::trigger_uwu() {
  clearOverlays(true);
  uwu_.tgt = 1.0f;
}

void MochiEyesEngine::trigger_xd() {
  clearOverlays(true);
  xd_.tgt = 1.0f;
}

void MochiEyesEngine::set_knocked(bool on) {
  if (on) {
    clearOverlays(true);
    spiral_ = 0.0f;
    blink();
  }
  knocked_.tgt = on ? 1.0f : 0.0f;
}

void MochiEyesEngine::set_sweat(bool on) {
  if (on) clearOverlays(false);
  sweat_.tgt = on ? 1.0f : 0.0f;
}

void MochiEyesEngine::set_curiosity(bool on) {
  if (on) {
    clearOverlays(false);
    curiousPhase_ = 0.0f;
  }
  curious_.tgt = on ? 1.0f : 0.0f;
}

void MochiEyesEngine::start_mouth_anim(int anim, uint32_t duration_ms) {
  clearOverlays(true);
  mouthAnimLeft_ = duration_ms / 1000.0f;
  mouthAnim_ = anim;
}

void MochiEyesEngine::trigger_sleep() {
  reset_emotions();
  // Auto-blink and idle would re-open the eyes while they close.
  autoBlink_ = false;
  idle_ = false;
  // Start fully open so is_sleep_done() cannot fire mid-blink.
  open_.cur = openL_.cur = openR_.cur = 1.0f;
  openSpeed_ = 1.5f;  // slow, graceful close
  open_.tgt = 0.0f;
  sleep_.tgt = 1.0f;
  sleepPhase_ = 0.0f;
  setMouthShape(MOUTH_FLAT);
  // No wind-up or head turn while falling asleep.
  trans_ = Transition{};
  dout_ = DirectorOut{};
  dirOpen_.snap(1.0f);
  instantCommit_ = true;
}

bool MochiEyesEngine::is_sleep_done() const { return open_.cur < 0.05f && sleep_.cur > 0.9f; }

void MochiEyesEngine::set_autoblinker(bool active, float interval, float variation) {
  autoBlink_ = active;
  blinkInterval_ = clampf(interval, 0.5f, 60.0f);
  blinkVariation_ = variation;
}

void MochiEyesEngine::set_idle_mode(bool active, float interval, float variation) {
  idle_ = active;
  idleInterval_ = interval;
  idleVariation_ = variation;
  if (active) idleCooldown_ = 0.5f;
}

void MochiEyesEngine::set_breathing(bool active, float intensity, float speed) {
  breathing_ = active;
  set_breathing_intensity(intensity);
  set_breathing_speed(speed);
  if (!active) squish_.tgt = 1.0f;
}

// The `gs` setting's default of 6 is the speed gaze always moved at (4/s).
void MochiEyesEngine::setGazeSpeed(float s) { gazeSpeed_ = clampf(s, 1.0f, 30.0f) * (4.0f / 6.0f); }
void MochiEyesEngine::setOpennessSpeed(float s) { openSpeed_ = clampf(s, 1.0f, 60.0f); }
void MochiEyesEngine::setSquishSpeed(float s) { squishSpeed_ = clampf(s, 1.0f, 60.0f); }

void MochiEyesEngine::set_breathing_intensity(float v) { breathIntensity_ = clampf(v, 0.0f, 0.2f); }
void MochiEyesEngine::set_breathing_speed(float v) { breathSpeed_ = clampf(v, 0.1f, 1.0f); }

void MochiEyesEngine::set_transition_style(int style) {
  style_ = static_cast<TransitionStyle>(
      style >= 0 && style < static_cast<int>(TransitionStyle::kCount) ? style : 0);
}

void MochiEyesEngine::set_depth_amount(float amount) { depth_ = clampf(amount, 0.0f, 1.0f); }

void MochiEyesEngine::set_eye_edges(int mode) { eyeEdges_ = static_cast<uint8_t>(mode < 0 ? 0 : (mode > 2 ? 2 : mode)); }

void MochiEyesEngine::set_head_pose(float yaw, float pitch, float roll) {
  manualYaw_ = clampf(yaw, -80.0f, 80.0f);
  manualPitch_ = clampf(pitch, -60.0f, 60.0f);
  manualRoll_ = clampf(roll, -60.0f, 60.0f);
}

void MochiEyesEngine::set_imu_tilt(float pitch_deg, float roll_deg) {
  imuPitch_ = clampf(pitch_deg, -45.0f, 45.0f);
  imuRoll_ = clampf(roll_deg, -45.0f, 45.0f);
}

}  // namespace pipo
