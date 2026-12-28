#pragma once

// What each expression looks like: eyes, eyebrows, cheeks, mouth, the little
// symbol beside the head and how the head moves. The face engine springs
// between looks; the boot, menu, clock and notification screens draw the same
// looks small, so Pipo is one character everywhere.

#include "pipo/face_raster.hpp"
#include "pipo/face_shapes.hpp"

#include <cstdint>

namespace pipo {

// Symbols that float beside the face.
enum class Fx : uint8_t {
  kNone,
  kHearts,
  kSparkles,
  kNotes,     // music notes drifting up
  kAnger,     // manga vein mark
  kSteam,     // puffs from both ears
  kDrop,      // sweat drop at the temple
  kGloom,     // dark lines over the brow
  kQuestion,
  kBang,
  kDots,      // "..."
  kSnooze,    // nose bubble and z's
};

// Little performances, looped while an expression shows: a few bytes of
// keyframes each instead of a stored animation.
enum class Act : uint8_t {
  kIdle,
  kHop,      // happy hops
  kDance,    // side to side
  kPout,     // turns away, checks whether you noticed
  kRage,     // trembles, swells, stamps
  kHide,     // sinks out of sight, peeks back up shaking
  kSigh,     // droops with a long breath
  kFret,     // glances about
  kPeer,     // leans in close
  kJump,     // startled into the air, lands wide-eyed
  kDoubt,    // tips the head, slow look up and down
  kEyeRoll,
  kDoze,     // nods off, jerks awake, nods off again
  kSneak,    // eyes slide side to side
  kSwoon,    // slow sway
  kHeartbeat,
  kTense,    // screws up tight, lets go
  kWonder,   // drifts closer, growing
  kPeek,     // leans in from one side, then the other
  kPuzzle,   // tips one way, blinks, tips the other
  kGiggle,
  kSob,
  kScan,     // Robo idle: sweeps the room
  kServo,    // Robo happy: nods and tips in clean steps
  kBoogie,   // Robo dance: square corners
  kWiggle,   // Bean idle: a hop and a shimmy
  kBoing,    // Bean happy: jelly bounce
  kCount
};

// Where an act has the head at one moment.
struct ActPose {
  float x = 0, y = 0;       // px
  float roll = 0, yaw = 0;  // degrees
  float sx = 0, sy = 0;     // stretch, 0.1 = 10%
  float open = 1;           // eyelids
  float mouth = 0;          // px the mouth gapes, 0 = the look's own mouth
};
// `snap` 1 eases all the way between keys; more gets there early and holds.
ActPose act_pose(Act act, float t, float snap = 1.0f);
float act_length(Act act);  // seconds for one loop

// Short wind-up played before the new expression lands.
enum AnticKind : uint8_t {
  ANTIC_NONE = 0,
  ANTIC_SQUASH,    // duck down before popping up
  ANTIC_STRETCH,   // rise up before sinking
  ANTIC_LOOKAWAY,  // glance the other way first
  ANTIC_SQUINT,    // narrow the eyes before opening into a smile
};

// Eyebrow: height above the eye centre, how far the inner end dips (angry
// > 0, sad < 0), arch and length. Length 0 hides it.
enum BrowParam : uint8_t { kBrowY, kBrowTilt, kBrowArch, kBrowLen, kBrowParams };

struct Look {
  // Left and right as seen on the screen, both drawn for the left side; the
  // right one is mirrored. Eyes are in EyeParam order in a 40x40 design
  // space with slopes x100; missing trailing values are 0.
  int8_t left[kEyeParams];
  int8_t right[kEyeParams];
  int8_t brow_l[kBrowParams];
  int8_t brow_r[kBrowParams];
  uint8_t cheeks;  // blush, 0-10
  MouthShape mouth;
  Fx fx;
  Act act;
  uint8_t antic;
  int8_t valence;  // -1 / 0 / +1; crossing signs uses a head turn in AUTO
  int8_t lean;     // head moves toward (+) or away from (-) the viewer
};

// Indexed by Expression, then the looks effects swap in.
enum ExtraLook : int {
  // Expressions by name, for code that doesn't use the engine.
  LOOK_NORMAL = 0,
  LOOK_GLEE = 2,
  LOOK_HAPPY = 3,
  LOOK_SAD = 4,
  LOOK_WORRIED = 5,
  LOOK_FOCUSED = 6,
  LOOK_SURPRISED = 8,
  LOOK_UNIMPRESSED = 11,
  LOOK_SLEEPY = 12,
  LOOK_JOY = 18,
  LOOK_UWU = 23,  // EXPR_COUNT
  LOOK_XD,
  LOOK_DIZZY,
  LOOK_CRY,
  LOOK_LOVE,
  LOOK_CURIOUS,
  LOOK_CONFUSED,
  LOOK_NERVOUS,
  LOOK_RAISED,
  LOOK_COUNT
};
const Look& face_look(int index);

// Eye styles: how every look is built and how it moves. A look describes the
// mood, a style the character wearing it.
struct EyeStyle {
  const char* name;
  float w, h;        // size of open eyes
  float apart;       // px further apart
  float corner;      // corner radius
  float line;        // thickness of closed eyes
  float brow;        // eyebrow length
  float blush;       // at least this much blush, 0-1
  float mouth;       // mouth size
  float omega, zeta; // springs: speed, and damping (< 1 wobbles)
  float pace, reach; // speed and size of the acts
  float snap;        // see act_pose()
  float blink_every; // s
  float blink_speed, gaze_speed;
  bool shutter;      // lids close flat, and blinks hide expression changes
  bool jelly;        // a blink squashes the whole face
  Act idle, happy, dance;  // replace kIdle, kHop and kDance
};
constexpr int kEyeStyles = 3;
const EyeStyle& eye_style(int index);
int eye_style_from_name(const char* name);  // -1 if unknown
Act styled_act(Act act, const EyeStyle& st);
// Restyles a design-space eye and eyebrow.
EyeShape style_eye(const EyeShape& s, const EyeStyle& st);
void style_brow(const int8_t* brow, const EyeStyle& st, float out[kBrowParams]);
EyeShape look_eye(const int8_t* params);

// Design-space eye -> pixels. `open` closes it (0 = shut into a soft arc);
// `mirror` is -1 for the right eye.
EyeShape scale_eye(const EyeShape& s, float sx, float sy, float open, float mirror, bool flat_lids = false);
// Eyebrow over an eye centred on (cx, cy); empty when hidden.
void build_brow(Path& path, const float* brow, float cx, float cy, float sx, float sy, float mirror);
void add_heart(Path& path, float cx, float cy, float scale);
// One frame of a symbol, t seconds after it appeared, at `amount` 0-1 of its
// size. `draw(path, fill)` is called for every piece, in face-local pixels.
void draw_fx(Fx fx, float t, float amount, Path& scratch, void (*draw)(void*, Path&, Fill), void* ctx);

// A small, flat Pipo for the other screens.
struct LittleFace {
  int look = 0;
  int style = 0;
  float cx = 64.0f, cy = 32.0f;  // screen px, between the eyes
  float scale = 1.0f;            // 1 = the size of the main face
  float sx = 1.0f, sy = 1.0f;    // squash and stretch
  float open = 1.0f;
  float look_x = 0.0f;           // px the eyes shift
  float look_y = 0.0f;
  float mouth_open = -1.0f;      // >= 0: a round mouth this many px high
  bool mouth = true;
  bool cheeks = true;
  Fill ink = Fill::kSolid;       // kClear draws dark on a lit card
};
void draw_little_face(Canvas& canvas, Path& scratch, const LittleFace& f);

}  // namespace pipo
