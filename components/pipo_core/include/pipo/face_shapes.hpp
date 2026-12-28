#pragma once

// Parametric outlines for the eyes and mouth, in face-local pixels
// (origin at the face centre, y down). The engine projects them in 3D.

#include "pipo/face_raster.hpp"

#include <cstdint>

namespace pipo {

// Eye shape. One rounded, sloped box that two deformations bend into
// other eye types:
//   bend  > 0 arches the eye up (closed happy "^"), < 0 cups it down ("u").
//         The thickness is kept along the curve, like bending a strip.
//   fold  > 0 pushes the middle of the eye inward, turning a thin upright
//         bar into a chevron (">" for the left eye; the right is mirrored).
//   star > 0 cuts a star out of the middle. Eyes are otherwise solid: on a
//         lit eye a dark glint reads as a hole, not as a shine.
enum EyeParam : uint8_t {
  kOx, kOy,      // centre offset
  kH, kW,        // size
  kSt, kSb,      // top / bottom edge slope (fraction of height)
  kRt, kRb,      // top / bottom corner radius
  kBend, kFold,  // deformations (px)
  kStar,
  kEyeParams
};

struct EyeShape {
  float p[kEyeParams];
  float operator[](int i) const { return p[i]; }
};

enum MouthShape : int8_t {
  MOUTH_SMILE = 0,
  MOUTH_FROWN,
  MOUTH_OPEN,
  MOUTH_OOO,
  MOUTH_FLAT,
  MOUTH_W,  // UwU cat mouth
  MOUTH_D,  // XD open mouth
  MOUTH_SMIRK,
  MOUTH_ZIGZAG,
  MOUTH_O,  // large open circle
  MOUTH_GRIN,  // wide open smile with a tongue
  MOUTH_POUT,
  MOUTH_WAVY,
  MOUTH_BLEP,  // smile with the tongue out
  MOUTH_GRIT,  // clenched teeth
  MOUTH_TINY,
  MOUTH_COUNT
};

// Eye outline centred on (cx, cy) plus the shape's own offset.
void build_eye(Path& path, const EyeShape& s, float cx, float cy);
// The star for kStar > 0; leaves the path empty otherwise.
void build_eye_star(Path& path, const EyeShape& s, float cx, float cy);
// Mouth of the given width with its top centre at (ax, ay).
void build_mouth(Path& path, int shape, float width, float open, float ax, float ay);

// A mouth described by a few continuous numbers, so animations (talking,
// chewing, trembling, laughing) can spring between poses instead of
// swapping shapes.
struct MouthPose {
  float width = 20.0f;  // px
  float open = 0.0f;    // px between the lips; below ~2.6 it is a closed line
  float curve = 0.0f;   // px the corners sit above (+, smile) or below the middle
  float round = 0.0f;   // 0 = wide, flat-sided opening, 1 = oval
  float tilt = 0.0f;    // px the right corner sits below the left
  float wave = 0.0f;    // px amplitude of a ripple along the lips
  float phase = 0.0f;   // ripple phase
  float dx = 0.0f;      // px sideways shift
};
// Mouth with its top near (ax, ay), like build_mouth.
void build_mouth_pose(Path& path, const MouthPose& m, float ax, float ay);

// Teardrop with its round bottom centred on (cx, cy), radius r and the
// tip `tip` px above the centre.
void add_teardrop(Path& path, float cx, float cy, float r, float tip);

// Dizzy spiral: a stroked Archimedean spiral from the centre out to
// `radius`, rotated by `angle` and turning clockwise when dir > 0.
void add_spiral(Path& path, float cx, float cy, float radius, float angle, float dir, float width);
// Four-pointed sparkle star of outer radius r.
void add_star(Path& path, float cx, float cy, float r);

// cos/sin for 0..180 degrees in 15 degree steps (13 entries).
const Vec2* half_circle();

}  // namespace pipo
