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

TransitionStyle autoStyle(Expression from, Expression to) {
  if (to == EXPR_SLEEPY || from == EXPR_SLEEPY) return TransitionStyle::kWipe;
  if (face_look(from).valence * face_look(to).valence < 0) return TransitionStyle::kTurn;
  // Side-eye expressions (the ones with a look-away wind-up) slide in.
  return face_look(to).antic == ANTIC_LOOKAWAY ? TransitionStyle::kSlide : TransitionStyle::kMorph;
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
  mouthW_.snap(20.0f);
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

  if (canvas_.valid()) {
    drawTears();
    // The symbols follow the head loosely, so they stay on the screen
    // whatever the act does.
    HeadPose loose = pose_;
    loose.roll *= 0.35f;
    loose.yaw *= 0.35f;
    loose.tx *= 0.35f;
    loose.ty = std::min(4.0f, loose.ty * 0.35f);
    loose.z = 0.0f;
    loose.sx = loose.sy = 1.0f;
    proj_.setup(loose, screenW_ * 0.5f, screenH_ * 0.5f);
    // A yawn pops the sleep bubble.
    const float wide = fx_ == Fx::kSnooze ? clampf(1.0f - actPose_.mouth * actAmount_ * 0.3f, 0.0f, 1.0f) : 1.0f;
    draw_fx(fx_, fxT_, fxAmount_.cur * wide, path_, drawPiece, this);
    drawFlood();
  }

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
  const EyeStyle& st = *look_style_;
  squish_.step(10.0f, dt);
  gazeX_.step(st.gaze_speed, dt);
  gazeY_.step(st.gaze_speed, dt);
  mouthW_.step(20.0f * st.mouth, 14.0f, 0.6f, dt);
  love_.step(5.0f, dt);
  mouthOpen_.step(15.0f, dt);
  heart_.step(8.0f, dt);
  for (Eased* e : {&knocked_, &sweat_, &curious_, &uwu_, &xd_, &cry_, &confused_, &raised_}) e->step(4.0f, dt);
  sleep_.step(3.0f, dt);

  // An effect taking over (or releasing) the eyes morphs with a pop.
  if (shownPreset() != shownPreset_) {
    applyTargets();
    faceSY_.v += 1.6f;
    faceSX_.v -= 1.0f;
  }
  // Eye shapes spring toward their targets: under-damped, so a new
  // expression overshoots slightly and settles (squash & stretch morph).
  leftShape_.step(leftTarget_, st.omega, st.zeta, dt);
  rightShape_.step(rightTarget_, st.omega, st.zeta, dt);
  const Look& look = face_look(shownPreset_);
  float brow_l[kBrowParams], brow_r[kBrowParams];
  style_brow(look.brow_l, st, brow_l);
  style_brow(look.brow_r, st, brow_r);
  for (int k = 0; k < kBrowParams; ++k) {
    // A little behind the eyes, so the brows follow through.
    brow_[0][k].step(brow_l[k], st.omega * 0.77f, st.zeta, dt);
    brow_[1][k].step(brow_r[k], st.omega * 0.77f, st.zeta, dt);
  }
  cheeks_.tgt = std::max(st.blush, look.cheeks * 0.1f);
  cheeks_.step(6.0f, dt);
  updateAct(dt);

  faceSX_.step(dout_.scaleX, dout_.scaleOmega, dout_.scaleZeta, dt);
  faceSY_.step(dout_.scaleY, dout_.scaleOmega, dout_.scaleZeta, dt);
  dirOpen_.step(dout_.open, dout_.openOmega, dout_.openZeta, dt);
  mouthPop_.step(1.0f, 22.0f, 0.5f, dt);
}

void MochiEyesEngine::updateTimers(float dt) {
  if (love_.tgt > 0.5f) heartPulse_ += dt * 10.0f;
  updateMouthPose(dt);
  updateTears(dt);

  // Laugh closes the mouth when it has faded.
  const bool laugh_fading = laugh_.remaining <= 0.0f && laugh_.intensity > 0.0f;
  laugh_.step(dt);
  if (laugh_fading && laugh_.intensity <= 0.1f) laugh_.intensity = 0.0f;
  if (laugh_.intensity > 0.1f) laugh_.phase += dt;

  if (knocked_.cur > 0.1f) spiral_ += dt * 8.0f;

  updateBlink(dt);

  if (breathing_) {
    breathPhase_ += dt * breathSpeed_ * 6.28318f;
    squish_.tgt = 1.0f + std::sin(breathPhase_) * breathIntensity_;
  }

  if (!breathing_) squish_.tgt = 1.0f;

  updateGlance(dt);
}

// Neutral, with nobody telling Pipo where to look.
bool MochiEyesEngine::idling() const {
  return face_look(shownPreset_).act == Act::kIdle && gazeX_.tgt == 0.0f && gazeY_.tgt == 0.0f && !trans_.active &&
         sleep_.tgt < 0.5f && mouthAnim_ == 0;
}

// Eyes dart somewhere, stay a while and move on, never on a beat: quick
// double looks, long stares, and home again more often than not.
void MochiEyesEngine::updateGlance(float dt) {
  const auto chance = [](int percent) { return std::rand() % 100 < percent; };
  const auto between = [](float lo, float hi) { return lo + (hi - lo) * (std::rand() % 1000) * 0.001f; };
  glanceLeft_ -= dt;
  if (!idling() || act_ != Act::kIdle) {
    glanceX_.tgt = glanceY_.tgt = 0.0f;
    glanceLeft_ = std::max(glanceLeft_, 0.4f);
  } else if (glanceLeft_ <= 0.0f) {
    const bool away = glanceX_.tgt != 0.0f || glanceY_.tgt != 0.0f;
    if (away && chance(55)) {
      glanceX_.tgt = glanceY_.tgt = 0.0f;
      glanceLeft_ = between(0.8f, 3.6f);
    } else {
      const float x = between(-0.62f, 0.62f);
      if (std::fabs(x - glanceX_.tgt) > 0.55f && chance(45)) blink();  // big looks often take a blink along
      glanceX_.tgt = x;
      glanceY_.tgt = between(-0.42f, 0.3f);
      glanceLeft_ = chance(35) ? between(0.16f, 0.4f) : between(0.6f, 2.4f);
    }
  }
  glanceX_.step(14.0f, dt);  // eyes dart, they don't drift
  glanceY_.step(14.0f, dt);
}

// Plays the current look's act and swaps the symbol beside the head.
void MochiEyesEngine::updateAct(float dt) {
  const Look& look = face_look(shownPreset_);
  const EyeStyle& st = *look_style_;
  Act act = styled_act(look.act, st);
  if (look.act == Act::kIdle) {
    // One loop of a small act, then a random while of just looking about.
    static const Act kExtras[] = {Act::kPuzzle, Act::kSwoon, Act::kPeer, Act::kWiggle};
    act = Act::kIdle;
    if (!idling()) {
      idleActLeft_ = std::max(idleActLeft_, 2.0f);
    } else if (act_ != Act::kIdle && idleActLeft_ < 0.0f) {
      if (actT_ < act_length(act_)) act = act_;
      else idleActLeft_ = 5.0f + (std::rand() % 90) * 0.1f;
    } else if ((idleActLeft_ -= dt) < 0.0f) {
      act = std::rand() % 100 < 60 ? st.idle : kExtras[std::rand() % 4];
    }
  }
  if (act != act_) {
    act_ = act;
    actT_ = 0.0f;
    actAmount_ = 0.0f;
  }
  // Waits for the new face to land, then eases in, so an act never fights
  // the transition.
  if (!trans_.active || trans_.swapped) {
    actT_ += dt * st.pace;
    actAmount_ = std::min(1.0f, actAmount_ + dt * 5.0f);
  }
  actPose_ = act_pose(act_, actT_, st.snap);
  for (float* v : {&actPose_.x, &actPose_.y, &actPose_.roll, &actPose_.yaw, &actPose_.sx, &actPose_.sy}) *v *= st.reach;

  const Fx want = sleep_.tgt > 0.5f ? Fx::kSnooze : look.fx;
  if (fx_ != want) {
    fxAmount_.tgt = 0.0f;
    if (fxAmount_.cur < 0.08f || fx_ == Fx::kNone) {
      fx_ = want;
      fxT_ = 0.0f;
      fxAmount_.cur = 0.0f;
    }
  }
  if (fx_ == want) fxAmount_.tgt = want == Fx::kNone ? 0.0f : 1.0f;
  fxT_ += dt;
  fxAmount_.step(fxAmount_.tgt > 0.0f ? 7.0f : 18.0f, dt);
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
  static const float kSpeed[4] = {0.0f, 6.0f, 18.0f, 14.0f};  // 0 = the style's
  if (type < 4) {
    openSpeed_ = kSpeed[type] > 0.0f ? kSpeed[type] : look_style_->blink_speed;
    if (look_style_->shutter) openSpeed_ = look_style_->blink_speed;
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
  blinkCooldown_ = std::max(1.0f, look_style_->blink_every + variation * 3.0f);
  if (look_style_->jelly) {
    faceSY_.v -= 2.4f;
    faceSX_.v += 1.8f;
  }
}

// ---------------------------------------------------------------------------
// Transition director
// ---------------------------------------------------------------------------
// Effects that take over the eyes (and their priority).
int MochiEyesEngine::shownPreset() const {
  if (knocked_.tgt > 0.5f) return LOOK_DIZZY;
  if (xd_.tgt > 0.5f) return LOOK_XD;
  if (uwu_.tgt > 0.5f) return LOOK_UWU;
  if (cry_.tgt > 0.5f) return LOOK_CRY;
  if (love_.tgt > 0.5f) return LOOK_LOVE;
  if (confused_.tgt > 0.5f) return LOOK_CONFUSED;
  if (sweat_.tgt > 0.5f) return LOOK_NERVOUS;
  if (curious_.tgt > 0.5f) return LOOK_CURIOUS;
  if (raised_.tgt > 0.5f) return LOOK_RAISED;
  if (laugh_.intensity > 0.1f) return EXPR_JOY;
  return expr_;
}

void MochiEyesEngine::applyTargets() {
  shownPreset_ = shownPreset();
  leftTarget_ = style_eye(look_eye(face_look(shownPreset_).left), *look_style_);
  rightTarget_ = style_eye(look_eye(face_look(shownPreset_).right), *look_style_);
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
  if (style == TransitionStyle::kAuto) {
    style = autoStyle(expr_, trans_.to);
    if (look_style_->shutter && style == TransitionStyle::kMorph) style = TransitionStyle::kWipe;
  }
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
  trans_.antic = own_motion ? static_cast<uint8_t>(ANTIC_NONE) : face_look(trans_.to).antic;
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
        dout_.open = 0.1f;  // snaps nearly shut, then springs open
        dout_.openOmega = 46.0f;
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
  const float yaw_t = (gazeX_.cur + glanceX_.cur) * 44.0f * d + drift_yaw + manualYaw_ + dout_.yawOffset + actPose_.yaw * actAmount_ * d;
  float pitch_t = -(gazeY_.cur + glanceY_.cur) * 22.0f * d + drift_pitch + manualPitch_ + imuPitch_ * 0.4f * d;
  float roll_t = drift_roll + manualRoll_ + imuRoll_ * 0.4f * d;

  roll_t += actPose_.roll * actAmount_ * d * 1.6f;
  // Dizzy wobbles the head; laughing bobs it; sleep nods off.
  if (knocked_.cur > 0.05f) roll_t += std::sin(spiral_ * 0.5f) * 9.0f * knocked_.cur * d;
  if (laugh_.intensity > 0.05f) {
    pitch_t += std::sin(laugh_.phase * 20.0f) * 5.0f * laugh_.intensity * d;
  }
  pitch_t -= 10.0f * sleep_.cur * d;
  if (posed_) pitch_t += mp_.open.x * 0.5f * d;

  const float z_t = face_look(shownPreset_).lean * d;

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
  // Acts move the head directly: springs would round off the hops.
  const float a = actAmount_;
  pose_.tx = (gazeX_.cur + glanceX_.cur) * max_gaze_x * translate + actPose_.x * a;
  pose_.ty = (gazeY_.cur + glanceY_.cur) * max_gaze_y * translate + actPose_.y * a;
  if (laugh_.intensity > 0.1f) pose_.ty += std::sin(laugh_.phase * 20.0f) * 2.0f * laugh_.intensity;
  pose_.sx = faceSX_.x * (1.0f + actPose_.sx * a);
  pose_.sy = faceSY_.x * (1.0f + actPose_.sy * a);
}

// ---------------------------------------------------------------------------
// Face rendering
// ---------------------------------------------------------------------------
FaceState MochiEyesEngine::currentFace() const {
  FaceState f;
  f.left = leftShape_.value();
  f.right = rightShape_.value();
  const float lid = std::max(0.0f, dirOpen_.x) * (1.0f + (actPose_.open - 1.0f) * actAmount_);
  for (int k = 0; k < kBrowParams; ++k) {
    f.browL[k] = brow_[0][k].x;
    f.browR[k] = brow_[1][k].x;
  }
  f.cheeks = cheeks_.cur;
  f.gape = actPose_.mouth * actAmount_;
  f.hearts = love_.cur > 0.05f ? heart_.cur : 0.0f;
  f.openL = open_.cur * openL_.cur * lid;
  f.openR = open_.cur * openR_.cur * lid;
  f.squish = squish_.cur;
  // Effects bring their own mouth.
  f.mouth = shownPreset_ >= EXPR_COUNT ? face_look(shownPreset_).mouth : mouth_;
  f.mouthOpen = mouthOpen_.cur;
  f.mouthPop = mouthPop_.x;
  f.cyclops = cyclops_;
  f.dizzy = knocked_.cur;
  f.spin = spiral_;
  f.posed = posed_;
  f.pose.width = mouthW_.x * 0.68f * mp_.width.x;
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

// The mouth sits between the eyes, level with their lower half: a small
// face in the middle of a big head is what makes it cute. Where the eyes
// leave no room it goes below them.
float MochiEyesEngine::mouthAnchorY(const FaceState& face) const {
  const float sx = eyeW_ / 40.0f;
  const float sy = eyeH_ / 40.0f;
  const auto inner = [&](const EyeShape& e) { return (e[kOx] + e[kW] * 0.5f + std::max(0.0f, e[kFold])) * sx; };
  const float gap = eyeW_ + spacing_ - inner(face.left) - (face.cyclops ? 0.0f : inner(face.right));
  const float tall = std::max(face.left[kH] + face.left[kOy] * 2.0f, face.right[kH] + face.right[kOy] * 2.0f) * sy;
  const float between = eyeCenterY() + 11.0f * sy;
  const float below = std::max(between, eyeCenterY() + tall * 0.5f + 1.0f);
  const float room = clampf((gap - mouthW_.x * 0.62f) * 0.2f, 0.0f, 1.0f);
  return below + (between - below) * room;
}

void MochiEyesEngine::drawPiece(void* self, Path&, Fill fill) {
  static_cast<MochiEyesEngine*>(self)->fillPath(fill, 0.0f);  // always path_
}

void MochiEyesEngine::renderFace(const FaceState& face, float offsetX, bool primary) {
  HeadPose pose = pose_;
  pose.tx += offsetX;
  proj_.setup(pose, screenW_ * 0.5f, screenH_ * 0.5f);

  const float scale_x = eyeW_ / 40.0f;
  const float scale_y = (eyeH_ / 40.0f) * face.squish;

  // Design-space shape -> pixels. The right eye mirrors the preset.
  EyeShape eyes[2];
  for (int i = 0; i < 2; ++i) {
    const EyeShape& s = i ? face.right : face.left;
    const float open = i ? face.openR : face.openL;
    const float mirror = i ? -1.0f : 1.0f;
    eyes[i] = scale_eye(s, scale_x, scale_y, open, mirror, look_style_->shutter);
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

    if (face.hearts > 0.05f) {
      const float beat = 1.0f + std::sin(heartPulse_) * 0.06f;
      local_.clear();
      add_heart(local_, eye_cx[i] + eyes[i][kOx], eye_cy, face.hearts * beat * 0.98f * std::min(scale_x, scale_y));
      if (rim && canvas_.valid()) fillCopy(local_, rim_fill, -rim_z * 0.6f);
      fillCopy(local_, Fill::kSolid, 0.0f);
    }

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

    build_eye_star(path_, eyes[i], eye_cx[i], eye_cy);
    if (path_.nc) fillPath(Fill::kClear, 0.0f);

    const float mirror = i ? -1.0f : 1.0f;
    build_brow(path_, i ? face.browR : face.browL, eye_cx[i], eye_cy, scale_x, scale_y, mirror);
    if (path_.nc) fillPath(Fill::kSolid, 0.0f);
    if (face.cheeks > 0.1f) {
      path_.clear();
      path_.ellipse(eye_cx[i] - 19.0f * scale_x * mirror, eye_cy + 15.0f * scale_y, 6.5f * scale_x * face.cheeks,
                    3.2f * scale_y * std::min(1.0f, face.cheeks * 1.3f));
      fillPath(Fill::kDither50, 0.0f);
    }
  }

  if (primary) drawDizzyStars(face, true);

  // Mouth
  const float ay = mouthAnchorY(face);
  if (face.gape > 1.5f && !face.posed) {
    path_.clear();
    const float r = face.gape * 0.5f;
    path_.ellipse(0.0f, ay + r, r * 0.95f, r);
    if (r > 4.0f) path_.ellipse(0.0f, ay + r * 1.35f, r * 0.45f, r * 0.3f, true);
  } else if (face.posed) {
    build_mouth_pose(path_, face.pose, 0.0f, ay);
  } else {
    build_mouth(path_, face.mouth, mouthW_.x, face.mouthOpen, 0.0f, ay);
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
  const bool active = mouthAnim_ != 0 || laughing;

  // Rest pose that lines up with the static mouth shapes.
  float rest_curve = 0.0f;
  if (mouth_ == MOUTH_SMILE || mouth_ == MOUTH_GRIN || mouth_ == MOUTH_W) rest_curve = 4.5f;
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
  // Cry for long enough and the room fills up.
  flood_ = clampf(flood_ + dt * (cry_.tgt > 0.5f ? 0.14f : -1.6f), 0.0f, 1.0f);
  if (cry_.cur < 0.05f) return;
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

// The tears collect at the bottom of the screen, in screen space, so Pipo
// bobs in them.
void MochiEyesEngine::drawFlood() {
  if (flood_ < 0.03f) return;
  const float top = screenH_ - 15.0f * flood_;
  for (int layer = 0; layer < 2; ++layer) {
    path_.clear();
    for (int i = 0; i <= 16; ++i) {
      path_.add(i * screenW_ / 16.0f, top + layer * 3.0f + 1.7f * std::sin(i * 0.9f + time_ * (layer ? 3.1f : -2.4f)));
    }
    path_.add(screenW_, screenH_);
    path_.add(0.0f, screenH_);
    path_.close_contour();
    canvas_.fill(path_, layer ? Fill::kDither50 : Fill::kDither25);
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

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------
void MochiEyesEngine::setExpression(Expression expr) {
  // Applied by the director on the next frame (see processPending).
  pendingExpr_ = expr < EXPR_COUNT ? expr : EXPR_NORMAL;
  pendingMouth_ = face_look(pendingExpr_).mouth;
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
  if (!all) return;
  raised_.set(0.0f);
  curious_.set(0.0f);
  sweat_.set(0.0f);
  sleep_.set(0.0f);
  curiousPhase_ = 0.0f;
  confused_.set(0.0f);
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

void MochiEyesEngine::anim_laugh() {
  clearOverlays(true);
  laugh_.remaining = 1.6f;
  laugh_.intensity = 1.0f;
  laugh_.phase = 0.0f;
}

void MochiEyesEngine::anim_confused() {
  clearOverlays(true);
  confused_.tgt = 1.0f;
}

void MochiEyesEngine::set_eyebrows(bool on) { raised_.tgt = on ? 1.0f : 0.0f; }

void MochiEyesEngine::anim_love() {
  clearOverlays(true);
  love_.tgt = heart_.tgt = 1.0f;
  heartPulse_ = 0.0f;
}

void MochiEyesEngine::anim_cry() {
  clearOverlays(true);
  setExpression(EXPR_SAD);
  cry_.tgt = 1.0f;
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
  // Auto-blink would re-open the eyes while they close.
  autoBlink_ = false;
  // Start fully open so is_sleep_done() cannot fire mid-blink.
  open_.cur = openL_.cur = openR_.cur = 1.0f;
  openSpeed_ = 1.5f;  // slow, graceful close
  open_.tgt = 0.0f;
  sleep_.tgt = 1.0f;
  setMouthShape(MOUTH_TINY);
  // No wind-up or head turn while falling asleep.
  trans_ = Transition{};
  dout_ = DirectorOut{};
  dirOpen_.snap(1.0f);
  instantCommit_ = true;
}

bool MochiEyesEngine::is_sleep_done() const { return open_.cur < 0.05f && sleep_.cur > 0.9f; }

void MochiEyesEngine::set_eye_style(int index) {
  if (index < 0 || index >= kEyeStyles || index == styleIndex_) return;
  styleIndex_ = index;
  look_style_ = &eye_style(index);
  openSpeed_ = look_style_->blink_speed;
  applyTargets();
  // Pops into the new shape, with a blink to hide the join.
  faceSY_.v += 2.6f;
  faceSX_.v -= 1.6f;
  mouthPop_.snap(0.3f);
  blink();
}

void MochiEyesEngine::set_breathing(bool active, float intensity, float speed) {
  breathing_ = active;
  set_breathing_intensity(intensity);
  set_breathing_speed(speed);
  if (!active) squish_.tgt = 1.0f;
}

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
