#include "pipo/face_shapes.hpp"

#include <algorithm>
#include <cmath>

namespace pipo {

namespace {

float clamp1(float v) { return v < -1.0f ? -1.0f : (v > 1.0f ? 1.0f : v); }

// Adds a closed outline to the path. With `split`, every segment is cut
// into an even number of pieces so the deformations bend smoothly; the
// even count puts a vertex at each segment's midpoint, which is where a
// chevron's tip goes. Pieces are about 3 px, longer on big eyes so the
// outline stays under 48 + 2 * n points whatever the eye size.
float cheb(Vec2 a, Vec2 b) {
  const float dx = std::fabs(b.x - a.x);
  const float dy = std::fabs(b.y - a.y);
  return dx > dy ? dx : dy;
}

void add_outline(Path& path, const Vec2* pts, int n, bool split) {
  float step = 3.0f;
  if (split) {
    float perimeter = 0.0f;
    for (int i = 0; i < n; ++i) perimeter += cheb(pts[i], pts[i + 1 < n ? i + 1 : 0]);
    if (perimeter > 48.0f * step) step = perimeter / 48.0f;
  }
  for (int i = 0; i < n; ++i) {
    const Vec2 a = pts[i];
    if (!split) {
      path.add(a.x, a.y);
      continue;
    }
    const Vec2 b = pts[i + 1 < n ? i + 1 : 0];
    int pieces = static_cast<int>(cheb(a, b) / step) + 1;
    pieces += pieces & 1;
    const float inv = 1.0f / static_cast<float>(pieces);
    for (int j = 0; j < pieces; ++j) path.add(a.x + (b.x - a.x) * (j * inv), a.y + (b.y - a.y) * (j * inv));
  }
  path.close_contour();
}

// Applies fold and bend around the eye centre (ex, ey). hw/hh are the half
// width and half height of the undeformed eye.
void deform(Path& path, float ex, float ey, float hw, float hh, float bend, float fold) {
  for (int i = 0; i < path.n; ++i) {
    float x = path.pts[i].x - ex;
    float y = path.pts[i].y - ey;
    // Fold: a V-shaped push, strongest at mid-height.
    x += fold * (1.0f - std::fabs(clamp1(y / hh)));
    // Bend: the centre line becomes the parabola y = -bend * (1 - u^2).
    // Strong bends keep each point's distance from it along its normal, so
    // arcs keep an even thickness; gentle bends just shift points up or
    // down, so a boxy eye keeps square sides with a slight curve.
    const float u = clamp1(x / hw);
    const float slope = 2.0f * bend * u / hw;
    const float inv_len = 1.0f / std::sqrt(1.0f + slope * slope);
    const float k = clamp1((std::fabs(bend) - 4.0f) * 0.25f);
    const float normal = k > 0.0f ? k : 0.0f;
    path.pts[i] = Vec2{ex + x - y * slope * inv_len * normal,
                       ey - bend * (1.0f - u * u) + y * (normal * inv_len + 1.0f - normal)};
  }
}

constexpr float kDeformMin = 0.05f;  // below this a deformation is skipped

// Adds the half ellipse below (dir 1) or above (dir -1) the chord through
// (cx, y), wound the same way as the mouth's outer contour, or the
// opposite way when `hole` is set.
void half_ellipse(Path& path, float cx, float y, float rx, float ry, float dir, bool hole) {
  const Vec2* hc = half_circle();
  // Downward halves run right -> left; flip the order for upward ones so
  // every solid contour winds the same way.
  const bool forward = (dir > 0.0f) != hole;
  for (int k = 0; k <= 12; ++k) {
    const int i = forward ? k : 12 - k;
    path.add(cx + rx * hc[i].x, y + dir * ry * hc[i].y);
  }
  path.close_contour();
}

}  // namespace

void add_spiral(Path& path, float cx, float cy, float radius, float angle, float dir, float width) {
  // r grows linearly over 2.25 turns; 30 samples keeps chords under ~5 px
  // at the default eye size and leaves room in the path for the hub.
  constexpr int kSamples = 30;
  constexpr float kTurns = 2.25f * 6.2831853f;
  const float r0 = width * 0.8f;
  Vec2 line[kSamples];
  for (int i = 0; i < kSamples; ++i) {
    const float t = static_cast<float>(i) / (kSamples - 1);
    const float a = angle + dir * t * kTurns;
    const float r = r0 + (radius - r0) * t;
    line[i] = Vec2{cx + std::cos(a) * r, cy + std::sin(a) * r};
  }
  path.stroke(line, kSamples, width);
}

void build_mouth_pose(Path& path, const MouthPose& m, float ax, float ay) {
  path.clear();
  constexpr int kN = 12;
  constexpr float kLine = 1.35f;  // half thickness of a closed mouth
  const float hw = m.width * 0.5f;
  if (hw < 1.0f) return;
  // Opening grows mostly downward, away from the eyes.
  const float base = ay + 2.0f + m.open * 0.4f;

  const auto profile = [&](float u) {
    const float u2 = u * u;
    const float flat = 1.0f - u2 * u2 * u2 * u2;  // flat sides, rounded corners
    const float oval = std::sqrt(u2 < 1.0f ? 1.0f - u2 : 0.0f);
    return flat + (oval - flat) * m.round;
  };
  const auto centre = [&](float u) {
    return base + m.curve * (0.5f - u * u) + m.tilt * u * 0.5f + m.wave * std::sin(m.phase + u * 3.5f);
  };

  float top[kN + 1], bot[kN + 1], xs[kN + 1];
  for (int i = 0; i <= kN; ++i) {
    const float u = -1.0f + 2.0f * i / kN;
    const float half = std::max(kLine, m.open * 0.5f * profile(u));
    const float yc = centre(u);
    xs[i] = ax + m.dx + u * hw;
    top[i] = yc - half;
    bot[i] = yc + half;
  }
  for (int i = 0; i <= kN; ++i) path.add(xs[i], top[i]);
  for (int i = kN; i >= 0; --i) path.add(xs[i], bot[i]);
  path.close_contour();
}

void add_teardrop(Path& path, float cx, float cy, float r, float tip) {
  // Round bottom from -30 to 210 degrees (y down), then the tip on top.
  for (int k = 0; k <= 10; ++k) {
    const float a = (-30.0f + 24.0f * k) * 0.017453293f;
    path.add(cx + std::cos(a) * r, cy + std::sin(a) * r);
  }
  path.add(cx, cy - tip);
  path.close_contour();
}

void add_star(Path& path, float cx, float cy, float r) {
  // Points at 0/90/180/270 degrees, waist at the diagonals.
  static const float kPts[8][2] = {{0.0f, -1.0f}, {0.3f, -0.3f}, {1.0f, 0.0f},  {0.3f, 0.3f},
                                   {0.0f, 1.0f},  {-0.3f, 0.3f}, {-1.0f, 0.0f}, {-0.3f, -0.3f}};
  for (const auto& p : kPts) path.add(cx + p[0] * r, cy + p[1] * r);
  path.close_contour();
}

const Vec2* half_circle() {
  static Vec2 table[13];
  static bool ready = false;
  if (!ready) {
    for (int i = 0; i < 13; ++i) {
      const float a = 3.14159265f * static_cast<float>(i) / 12.0f;
      table[i] = Vec2{std::cos(a), std::sin(a)};
    }
    ready = true;
  }
  return table;
}

// Rounded box with sloped top and bottom edges (the esp32-eyes look),
// then the optional fold / bend deformations.
void build_eye(Path& path, const EyeShape& s, float cx, float cy) {
  path.clear();
  const float w = s[kW];
  const float h = s[kH] < 1.0f ? 1.0f : s[kH];
  if (w < 2.0f) return;

  const float l = cx + s[kOx] - w * 0.5f;
  const float r = l + w;
  const float top = cy + s[kOy] - h * 0.5f;
  const float bot = top + h;
  const float dt = h * s[kSt] * 0.5f;
  const float db = h * s[kSb] * 0.5f;

  float rt = s[kRt] < 0.0f ? 0.0f : s[kRt];
  float rb = s[kRb] < 0.0f ? 0.0f : s[kRb];
  const float total = h + dt - db;
  if (rt > 0.0f && rb > 0.0f && total - 1.0f < rt + rb) {
    const float k = total > 1.0f ? (total - 1.0f) / (rt + rb) : 0.0f;
    rt *= k;
    rb *= k;
  }
  const float half_w = w * 0.5f;
  if (rt > half_w) rt = half_w;
  if (rb > half_w) rb = half_w;

  // Corner centres; very flat shapes can invert, so collapse to the middle.
  float tl_y = top - dt + rt;
  float tr_y = top + dt + rt;
  float br_y = bot + db - rb;
  float bl_y = bot - db - rb;
  if (tl_y > bl_y) tl_y = bl_y = (tl_y + bl_y) * 0.5f;
  if (tr_y > br_y) tr_y = br_y = (tr_y + br_y) * 0.5f;

  const float cxs[4] = {l + rt, r - rt, r - rb, l + rb};
  const float cys[4] = {tl_y, tr_y, br_y, bl_y};
  const float rads[4] = {rt, rt, rb, rb};
  const float corner_y[4] = {top - dt, top + dt, bot + db, bot - db};
  // Start angles 180, 270, 0, 90 degrees (y points down), then a quarter
  // arc in 22.5 degree steps.
  static const float kStartCos[4] = {-1.0f, 0.0f, 1.0f, 0.0f};
  static const float kStartSin[4] = {0.0f, -1.0f, 0.0f, 1.0f};
  static const float kQc[5] = {1.0f, 0.9238795f, 0.7071068f, 0.3826834f, 0.0f};
  static const float kQs[5] = {0.0f, 0.3826834f, 0.7071068f, 0.9238795f, 1.0f};

  Vec2 pts[20];
  int n = 0;
  for (int c = 0; c < 4; ++c) {
    if (rads[c] < 0.5f) {
      pts[n++] = Vec2{(c == 0 || c == 3) ? l : r, corner_y[c]};  // sharp corner
      continue;
    }
    for (int k = 0; k <= 4; ++k) {
      const float ux = kStartCos[c] * kQc[k] - kStartSin[c] * kQs[k];
      const float uy = kStartSin[c] * kQc[k] + kStartCos[c] * kQs[k];
      pts[n++] = Vec2{cxs[c] + ux * rads[c], cys[c] + uy * rads[c]};
    }
  }

  const float bend = s[kBend];
  const float fold = s[kFold];
  const bool deformed = std::fabs(bend) > kDeformMin || std::fabs(fold) > kDeformMin;
  add_outline(path, pts, n, deformed);
  if (deformed) deform(path, cx + s[kOx], cy + s[kOy], half_w, h * 0.5f, bend, fold);
}

void build_eye_star(Path& path, const EyeShape& s, float cx, float cy) {
  path.clear();
  const float r = std::min(s[kW], s[kH]) * 0.36f;
  if (s[kStar] > 0.5f && r > 3.0f) add_star(path, cx + s[kOx], cy + s[kOy], r);
}

// Everything is drawn for a 20 px mouth setting and scaled from there.
void build_mouth(Path& path, int shape, float width, float open, float ax, float ay) {
  path.clear();
  const float u = width / 20.0f;
  const float t = 2.6f * (u < 0.55f ? 0.6f : 1.0f);  // line thickness
  Vec2 line[13];
  // Parabola `w` wide whose ends sit `rise` above its middle.
  const auto curve = [&](float x, float y, float w, float rise) {
    for (int i = 0; i <= 8; ++i) {
      const float n = -1.0f + i * 0.25f;
      line[i] = Vec2{x + n * w * 0.5f, y + rise * (1.0f - n * n)};
    }
    path.stroke(line, 9, t);
  };
  // Lit half-moon with a dark tongue in the bottom.
  const auto moon = [&](float rx, float ry) {
    half_ellipse(path, ax, ay, rx, ry, 1.0f, false);
    if (rx > 4.0f) path.ellipse(ax, ay + ry * 0.6f, rx * 0.44f, ry * 0.19f, true);
  };
  switch (shape) {
    case MOUTH_SMILE:
      if (open > 0.1f) moon((5.0f + open * 3.0f) * u, (4.0f + open * 5.0f) * u);
      else curve(ax, ay + 0.5f, 13.0f * u, 4.6f * u);
      break;
    case MOUTH_FROWN:
      curve(ax, ay + 5.5f * u, 12.0f * u, -4.2f * u);
      break;
    case MOUTH_OPEN:
      moon(6.6f * u, 9.0f * u);
      break;
    case MOUTH_OOO:
      path.ellipse(ax, ay + 4.0f * u, 3.4f * u, 4.0f * u);
      if (u > 0.7f) path.ellipse(ax, ay + 4.0f * u, 1.3f * u, 1.8f * u, true);
      break;
    case MOUTH_FLAT:
      path.rrect(ax - 5.5f * u, ay + 2.0f * u, 11.0f * u, t, t * 0.5f);
      break;
    case MOUTH_W: {
      const Vec2* hc = half_circle();
      const float b = 4.1f * u;
      int n = 0;
      for (int i = 12; i >= 0; i -= 2) line[n++] = Vec2{ax - b + b * hc[i].x, ay + 0.5f + 4.8f * u * hc[i].y};
      for (int i = 10; i >= 0; i -= 2) line[n++] = Vec2{ax + b + b * hc[i].x, ay + 0.5f + 4.8f * u * hc[i].y};
      path.stroke(line, n, t * 0.95f);
      break;
    }
    case MOUTH_D:
      moon(11.0f * u, 12.0f * u);
      break;
    case MOUTH_SMIRK:
      for (int i = 0; i <= 6; ++i) {
        const float n = i / 6.0f;
        line[i] = Vec2{ax + (-6.0f + 13.0f * n) * u, ay + (3.6f + 1.6f * n - 5.4f * n * n * n) * u};
      }
      path.stroke(line, 7, t);
      break;
    case MOUTH_ZIGZAG:
      for (int i = 0; i <= 6; ++i) line[i] = Vec2{ax + (-9.0f + 3.0f * i) * u, ay + (i & 1 ? 1.0f : 5.0f) * u};
      path.stroke(line, 7, t * 0.9f);
      break;
    case MOUTH_O:
      path.ellipse(ax, ay + 5.5f * u, 5.0f * u, 6.4f * u);
      if (u > 0.55f) path.ellipse(ax, ay + 5.5f * u, 2.6f * u, 4.0f * u, true);
      break;
    case MOUTH_GRIN:
      moon(9.6f * u, 10.5f * u);
      break;
    case MOUTH_POUT:
      curve(ax, ay + 4.8f * u, 8.5f * u, -3.8f * u);
      break;
    case MOUTH_WAVY:
      for (int i = 0; i <= 12; ++i) {
        static const float kWave[8] = {0.0f, 0.7f, 1.0f, 0.7f, 0.0f, -0.7f, -1.0f, -0.7f};
        line[i] = Vec2{ax + (-9.0f + 1.5f * i) * u, ay + (3.0f - 2.1f * kWave[i & 7]) * u};
      }
      path.stroke(line, 13, t * 0.9f);
      break;
    case MOUTH_BLEP:
      half_ellipse(path, ax + 2.4f * u, ay + 4.2f * u, 3.6f * u, 5.6f * u, 1.0f, false);
      curve(ax, ay + 0.5f, 13.0f * u, 4.2f * u);
      break;
    case MOUTH_GRIT:
      path.rrect(ax - 9.0f * u, ay, 18.0f * u, 8.0f * u, 3.0f * u);
      if (u > 0.55f) {
        for (int i = 0; i < 4; ++i) path.rrect(ax + (-6.4f + 4.0f * i) * u, ay + 1.8f * u, 1.3f, 4.6f * u, 0.0f, true);
      }
      break;
    case MOUTH_TINY:
      path.rrect(ax - 2.4f * u, ay + 2.5f * u, 4.8f * u, t, t * 0.5f);
      break;
    default:
      break;
  }
}

}  // namespace pipo
