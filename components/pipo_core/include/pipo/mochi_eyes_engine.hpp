#pragma once

#include "pipo/display_backend.hpp"
#include "pipo/face_pose.hpp"
#include "pipo/face_raster.hpp"
#include "pipo/face_shapes.hpp"
#include "pipo/spring.hpp"

#include <cstdint>

namespace pipo {

enum Expression : uint8_t {
  EXPR_NORMAL = 0,
  EXPR_ANGRY,
  EXPR_GLEE,
  EXPR_HAPPY,
  EXPR_SAD,
  EXPR_WORRIED,
  EXPR_FOCUSED,
  EXPR_ANNOYED,
  EXPR_SURPRISED,
  EXPR_SKEPTIC,
  EXPR_FRUSTRATED,
  EXPR_UNIMPRESSED,
  EXPR_SLEEPY,
  EXPR_SUSPICIOUS,
  EXPR_SQUINT,
  EXPR_FURIOUS,
  EXPR_SCARED,
  EXPR_AWE,
  // Eye types beyond the esp32-eyes set.
  EXPR_JOY,      // closed happy arcs  ^ ^
  EXPR_SERENE,   // closed relaxed arcs  u u
  EXPR_SQUEEZE,  // squeezed shut  > <
  EXPR_BLANK,    // small dot eyes
  EXPR_SPARKLE,  // big eyes with a highlight band
  EXPR_COUNT
};

// Mood types (set_mood)
#define DEFAULT 0
#define TIRED 1
#define ANGRY 2
#define HAPPY 3

// Gaze directions (set_position), clockwise from north; 0 = centre.
#define POS_N 1
#define POS_NE 2
#define POS_E 3
#define POS_SE 4
#define POS_S 5
#define POS_SW 6
#define POS_W 7
#define POS_NW 8

// How an expression change is animated.
enum class TransitionStyle : uint8_t {
  kAuto = 0,  // pick per expression pair
  kMorph,     // springy squash & stretch morph
  kSlide,     // old face slides out, new one slides in
  kTurn,      // head turns away and back (card flip)
  kWipe,      // quick blink hides the swap
  kCount
};

struct EyeSprings {
  Spring s[kEyeParams];
  void snap(const EyeShape& t) {
    for (int i = 0; i < kEyeParams; ++i) s[i].snap(t[i]);
  }
  void step(const EyeShape& t, float omega, float zeta, float dt) {
    for (int i = 0; i < kEyeParams; ++i) s[i].step(t[i], omega, zeta, dt);
  }
  EyeShape value() const {
    EyeShape v;
    for (int i = 0; i < kEyeParams; ++i) v.p[i] = s[i].x;
    return v;
  }
};

// Everything needed to draw one face. A copy of the old face is kept while
// a slide transition runs.
struct FaceState {
  EyeShape left, right;
  float openL, openR, squish;
  int8_t mouth;
  float mouthOpen;
  float mouthPop;  // vertical mouth scale, springs back to 1 after a swap
  bool cyclops;
  float dizzy;  // knocked spiral amount, 0..1
  float spin;   // spiral and star orbit angle
  bool posed;   // mouth drawn from `pose` (talk, chew, wobble, laugh, cry)
  MouthPose pose;
};

class MochiEyesEngine {
 public:
  explicit MochiEyesEngine(DisplayBackend& display);

  void begin();
  void update(uint32_t now_ms);

  // Expressions are applied by the transition director on the next frame,
  // so a burst of calls (reset, mood, mouth, expression) becomes one change.
  void setExpression(Expression expr);
  void set_mood(int mood);
  void set_position(int pos);
  void set_mouth_type(int type);  // 1..10 = MouthShape + 1
  void set_gaze_manual(float x, float y);
  void reset_emotions();

  void blink();
  void wink(bool left);

  // Effects. Love, cry, uwu and xd stay until the next expression; confused
  // and laugh play for a fixed time, then fade out.
  void anim_love();
  void anim_cry();
  void anim_confused() { startTimed(confused_, 1.2f); }
  void anim_laugh() { startTimed(laugh_, 1.6f); }
  void trigger_uwu();
  void trigger_xd();
  void set_knocked(bool on);
  void set_sweat(bool on);
  void set_curiosity(bool on);
  void set_cyclops(bool on) { cyclops_ = on; }
  void set_hflicker(bool on, int amp) { hFlicker_ = on ? amp : 0; }
  void set_vflicker(bool on, int amp) { vFlicker_ = on ? amp : 0; }
  void set_eyebrows(bool) {}
  void set_mouth_enabled(bool) {}
  void start_mouth_anim(int anim, uint32_t duration_ms);

  void trigger_sleep();
  void triggerSleep() { trigger_sleep(); }
  bool is_sleep_done() const;
  // A transition, mouth animation or one-shot effect is running and needs
  // full frame rate; idle breathing, blinks and drift are fine slower.
  bool animating() const {
    return trans_.active || pendingDirty_ || mouthAnim_ != 0 ||
           confused_.intensity > 0.0f || laugh_.intensity > 0.0f;
  }

  void set_autoblinker(bool active, float interval, float variation);
  void set_idle_mode(bool active, float interval = 2.0f, float variation = 3.0f);
  void set_breathing(bool active, float intensity, float speed);
  void set_breathing(bool active) { set_breathing(active, breathIntensity_, breathSpeed_); }
  void set_breathing_intensity(float v);
  void set_breathing_speed(float v);
  bool get_breathing_enabled() const { return breathing_; }
  float get_breathing_intensity() const { return breathIntensity_; }
  float get_breathing_speed() const { return breathSpeed_; }

  void setGazeSpeed(float s) { gazeSpeed_ = s; }
  void setOpennessSpeed(float s) { openSpeed_ = s; }
  void setSquishSpeed(float s) { squishSpeed_ = s; }

  // Layout. Left/right pairs are kept for API compatibility; the left
  // value is used for both eyes.
  void set_width(int left, int) { eyeW_ = left; }
  void set_height(int left, int) { eyeH_ = left; }
  void set_space_between(int space) { spacing_ = space; }
  void set_border_radius(int left, int) { radius_ = left; }
  void set_mouth_size(int w, int h) { mouthW_ = w; mouthH_ = h; }
  int eye_width() const { return eyeW_; }
  int eye_height() const { return eyeH_; }
  int space_between() const { return spacing_; }
  int border_radius() const { return radius_; }
  int mouth_width() const { return mouthW_; }

  // 3D head and transitions.
  void set_transition_style(int style);
  int transition_style() const { return static_cast<int>(style_); }
  void set_depth_amount(float amount);  // 0 = flat 2D face, 1 = full depth
  float depth_amount() const { return depth_; }
  void set_eye_edges(int mode);  // side walls: 0 off, 1 dotted, 2 solid
  int eye_edges() const { return eyeEdges_; }
  void set_head_pose(float yaw, float pitch, float roll);  // manual, degrees
  void set_imu_tilt(float pitch_deg, float roll_deg);

  // Render time (simulation + raster, excluding the I2C send) over the
  // last 5 s window, in microseconds. Zero until the first window ends.
  uint32_t render_avg_us() const { return perfLastAvgUs_; }
  uint32_t render_max_us() const { return perfLastMaxUs_; }

 private:
  // Value that eases toward a target: cur += (tgt - cur) * (1 - e^(-k dt)).
  struct Eased {
    float cur = 0.0f, tgt = 0.0f;
    void set(float v) { cur = tgt = v; }
    void step(float speed, float dt);
  };
  // One-shot effect with a lifetime: full strength for `remaining`
  // seconds, then fades out.
  struct Timed {
    float intensity = 0.0f, remaining = 0.0f, phase = 0.0f;
    void step(float dt);
  };

  DisplayBackend& display_;

  // Layout (pixels).
  int16_t screenW_ = 128, screenH_ = 64;
  int16_t eyeW_ = 36, eyeH_ = 36, spacing_ = 10, radius_ = 8;
  int16_t mouthW_ = 20, mouthH_ = 6;

  // Eased state.
  Eased open_, openL_, openR_, squish_, gazeX_, gazeY_;
  Eased mouthOpen_, love_, heart_, knocked_, sweat_, curious_, uwu_, xd_, sleep_, cry_;
  float openSpeed_ = 12.0f, squishSpeed_ = 10.0f, gazeSpeed_ = 6.0f;

  // Shapes.
  EyeSprings leftShape_, rightShape_;
  EyeShape leftTarget_{}, rightTarget_{};
  int shownPreset_ = EXPR_NORMAL;  // expression, or an effect's eyes
  Expression expr_ = EXPR_NORMAL;
  MouthShape mouth_ = MOUTH_SMILE;
  bool cyclops_ = false;

  // Effects.
  Timed confused_, laugh_;
  float heartPulse_ = 0.0f, spiral_ = 0.0f, sobPhase_ = 0.0f;
  // One teardrop per eye: swells at the lid, then falls down the cheek.
  struct Tear {
    float grow = 0.0f, y = 0.0f, v = 0.0f, wait = 0.0f;
    bool falling = false;
  } tears_[2];
  // Unprojected eye centre x and bottom y from the last primary render.
  float eyeLocalX_[2] = {}, eyeLocalBottom_[2] = {};
  float curiousPhase_ = 0.0f, sleepPhase_ = 0.0f;
  float hFlicker_ = 0.0f, vFlicker_ = 0.0f;
  float sweatX_[3], sweatY_[3], sweatSize_[3];
  int mouthAnim_ = 0;  // 1 talk, 2 chew, 3 wobble
  float mouthAnimLeft_ = 0.0f;
  // Parametric mouth used by the animated modes, sprung between poses.
  struct MouthSprings {
    Spring open, width, round, curve, tilt, dx;
  } mp_;
  float mouthWave_ = 0.0f, mouthPhase_ = 0.0f, mouthBeat_ = 0.0f;
  int viseme_ = 0, syllablesLeft_ = 3;
  float visemeLeft_ = 0.0f;
  bool posed_ = false;

  // Timers.
  bool autoBlink_ = true, idle_ = false, breathing_ = true;
  float blinkCooldown_ = 2.0f, blinkInterval_ = 3.0f, blinkVariation_ = 3.0f;
  float idleCooldown_ = 0.0f, idleInterval_ = 2.0f, idleVariation_ = 3.0f;
  float breathPhase_ = 0.0f, breathSpeed_ = 0.3f, breathIntensity_ = 0.08f;

  uint32_t lastFrameMs_ = 0;
  float time_ = 0.0f;  // seconds since begin(), drives idle drift

  // Screen-space boxes of the drawn face, used to anchor the 2D overlays.
  struct Box {
    int16_t x, y, w, h;
    int16_t cx() const { return x + w / 2; }
    int16_t cy() const { return y + h / 2; }
  };
  Box eyeBox_[2]{}, mouthBox_{};
  uint8_t boxRadius_ = 2;

  // 3D rendering.
  Canvas canvas_;
  Path path_;
  Path local_;  // unprojected outline, reused for side walls
  Projector proj_;
  HeadPose pose_;
  Spring yaw_, pitch_, roll_, z_;
  Spring faceSX_, faceSY_;  // squash & stretch of the whole face
  Spring dirOpen_;          // director-owned eyelid multiplier
  Spring mouthPop_;
  float depth_ = 0.6f;
  uint8_t eyeEdges_ = 1;
  TransitionStyle style_ = TransitionStyle::kAuto;
  float manualYaw_ = 0.0f, manualPitch_ = 0.0f, manualRoll_ = 0.0f;
  float imuPitch_ = 0.0f, imuRoll_ = 0.0f;

  // Transition director.
  Expression pendingExpr_ = EXPR_NORMAL;
  int8_t pendingMouth_ = MOUTH_SMILE;
  bool pendingDirty_ = false;
  bool instantCommit_ = false;

  struct Transition {
    bool active = false;
    bool swapped = false;
    TransitionStyle style = TransitionStyle::kMorph;
    uint8_t antic = 0;
    float t = 0.0f;
    float anticDur = 0.0f;
    float swapT = 0.0f;
    Expression to = EXPR_NORMAL;
    int8_t mouthTo = MOUTH_SMILE;
    bool mouthChange = false;
    int8_t dir = 1;
  } trans_;

  // Director outputs, recomputed every frame.
  struct DirectorOut {
    float yawOffset = 0.0f, yawOmega = 16.0f, yawZeta = 0.7f;
    float scaleX = 1.0f, scaleY = 1.0f, scaleOmega = 20.0f, scaleZeta = 0.5f;
    float open = 1.0f, openOmega = 30.0f, openZeta = 0.8f;
    float slideNew = 0.0f;  // px offset of the new face
    float slideOld = 0.0f;  // px offset of the old face
    bool drawOld = false;
  } dout_;

  FaceState oldFace_{};
  uint8_t slideCounter_ = 0;

  // Render timing.
  uint32_t perfSumUs_ = 0, perfMaxUs_ = 0, perfFrames_ = 0, perfLastLogMs_ = 0;
  uint32_t perfLastAvgUs_ = 0, perfLastMaxUs_ = 0;

  void startTimed(Timed& t, float seconds);
  void clearOverlays(bool all);
  void setGaze(float x, float y);
  void setMouthShape(MouthShape shape);
  int shownPreset() const;
  void applyTargets();

  void updateParams(float dt);
  void updateTimers(float dt);
  void updateBlink(float dt);
  void processPending();
  void startTransition(bool mouthChange);
  void swapNow(bool snapShapes, bool popMouth);
  void updateDirector(float dt);
  void updatePose(float dt);

  FaceState currentFace() const;
  void renderFace(const FaceState& face, float offsetX, bool primary);
  void fillPath(Fill mode, float z);
  void fillCopy(const Path& src, Fill mode, float z);
  float mouthAnchorY(const FaceState& face) const;
  float eyeCenterY() const;

  void drawHeart(int16_t cx, int16_t cy, float scale);
  void drawLoveOverlay();
  void drawTears();
  void updateMouthPose(float dt);
  void updateTears(float dt);
  float spiralRadius() const;
  void drawDizzyStars(const FaceState& face, bool front);
  void drawBlush(float amount);
  void drawSweat();
  void drawSleepOverlay();
  void eraseEyes(int16_t pad);
  void fillRoundRect(int x, int y, int w, int h, int r, uint8_t color);
  void fillCircle(int x, int y, int r, uint8_t color);
  void drawLine(int x0, int y0, int x1, int y1);
};

}  // namespace pipo
