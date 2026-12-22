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
  constexpr float kLine = 1.3f;  // half thickness of a closed mouth
  const float hw = m.width * 0.5f;
  if (hw < 1.0f) return;
  // Opening grows mostly downward, away from the eyes.
  const float base = ay + 3.0f + m.open * 0.35f;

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

  // Hollow inside once the lips are far enough apart for a 2 px rim.
  constexpr float kRim = 2.0f;
  if (m.open > 2.0f * kRim + 1.5f && hw > kRim + 2.0f) {
    const float s = (hw - kRim) / hw;
    for (int i = kN; i >= 0; --i) {
      const float u = (-1.0f + 2.0f * i / kN) * s;
      const float half = std::max(0.0f, m.open * 0.5f * profile(u / s) - kRim);
      path.add(ax + m.dx + u * hw, centre(u) - half);
    }
    for (int i = 0; i <= kN; ++i) {
      const float u = (-1.0f + 2.0f * i / kN) * s;
      const float half = std::max(0.0f, m.open * 0.5f * profile(u / s) - kRim);
      path.add(ax + m.dx + u * hw, centre(u) + half);
    }
    path.close_contour();
  }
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

void build_eye_shine(Path& path, const EyeShape& s, float cx, float cy) {
  path.clear();
  // A short diagonal glint in the upper outer corner. Thins out as the eye
  // closes, then disappears.
  const float t = s[kShine] < s[kH] * 0.18f ? s[kShine] : s[kH] * 0.18f;
  if (t < 0.8f || s[kW] < 6.0f) return;
  const float hw = s[kW] * 0.5f;
  const float hh = s[kH] * 0.5f;
  const float gx = cx + s[kOx] - hw * 0.42f;
  const float gy = cy + s[kOy] - hh * 0.42f;
  const float a = (hw < hh ? hw : hh) * 0.32f;
  const Vec2 line[2] = {{gx - a, gy + a}, {gx + a, gy - a}};
  path.stroke(line, 2, t);
}

void build_mouth(Path& path, int shape, float width, float open, float ax, float ay) {
  path.clear();
  const float mw = width;
  const float mx = ax - mw * 0.5f;
  const float my = ay;
  const float cx = ax;
  Vec2 line[16];

  // Parabolic smile (k < 0) or frown (k > 0) across the mouth width.
  const auto curve = [&](float base, float k) {
    for (int i = 0; i <= 10; ++i) {
      const float x = mx + (mw + 1.0f) * i / 10.0f;
      const float n = (x - cx) / (mw * 0.5f);
      line[i] = Vec2{x, my + base + n * n * k};
    }
    path.vstroke(line, 11, 3.0f);
  };
  const auto ring = [&](float y, float ro, float ri) {
    path.circle(cx + 0.5f, my + y, ro);
    path.circle(cx + 0.5f, my + y, ri, true);
  };

  switch (shape) {
    case MOUTH_SMILE:
      if (open > 0.1f) {
        const float open_h = std::floor(open * 8.0f);
        const float ow = mw - 4.0f;
        const float oh = 4.0f + open_h;
        path.rrect(mx + 2.0f, my, ow, oh, oh * 0.5f);
        if (open_h > 2.0f) path.rrect(mx + 4.0f, my + 2.0f, ow - 4.0f, oh - 4.0f, (oh - 4.0f) * 0.5f, true);
      } else {
        curve(5.0f, -5.0f);
      }
      break;
    case MOUTH_FROWN:
      curve(0.0f, 4.0f);
      break;
    case MOUTH_OPEN:
      path.rrect(mx + 4.0f, my - 2.0f, mw - 8.0f, 10.0f, 4.0f);
      path.rrect(mx + 6.0f, my, mw - 12.0f, 6.0f, 3.0f, true);
      break;
    case MOUTH_OOO:
      ring(3.5f, 5.5f, 3.5f);
      break;
    case MOUTH_FLAT:
      path.rrect(mx + 2.0f, my + 2.0f, mw - 4.0f, 3.0f, 1.0f);
      break;
    case MOUTH_W: {
      const Vec2* hc = half_circle();
      const float bump = std::floor(mw / 4.5f);
      int n = 0;
      for (int i = 0; i <= 12; i += 2) line[n++] = Vec2{cx - bump - bump * hc[i].x, my + 0.5f + 6.0f * hc[i].y};
      for (int i = 12; i >= 0; i -= 2) line[n++] = Vec2{cx + 1.0f + bump + bump * hc[i].x, my + 0.5f + 6.0f * hc[i].y};
      path.stroke(line, n, 2.5f);
      break;
    }
    case MOUTH_D: {
      // Big laughing mouth: a half-moon outline with a tongue inside.
      const float rx = mw * 0.5f;
      const float ry = 11.0f;
      const float x = cx + 0.5f;
      half_ellipse(path, x, my, rx, ry, 1.0f, false);
      half_ellipse(path, x, my + 2.0f, rx - 2.5f, ry - 4.5f, 1.0f, true);
      half_ellipse(path, x, my + ry - 1.0f, rx * 0.55f, 4.5f, -1.0f, false);
      break;
    }
    case MOUTH_SMIRK:
      line[0] = Vec2{mx, my + 4.5f};
      line[1] = Vec2{mx + mw, my + 0.5f};
      path.stroke(line, 2, 3.0f);
      path.circle(mx + mw + 0.5f, my - 1.5f, 2.5f);
      break;
    case MOUTH_ZIGZAG: {
      const int segs = 5;
      const float seg_w = std::floor(mw / segs);
      float px = mx;
      line[0] = Vec2{px, my + 1.5f};
      for (int i = 0; i < segs; ++i) {
        const float nx = (i == segs - 1) ? mx + mw : px + seg_w;
        line[i + 1] = Vec2{nx, my + 1.5f + ((i + 1) % 2 == 0 ? 0.0f : 4.0f)};
        px = nx;
      }
      path.stroke(line, segs + 1, 3.0f);
      break;
    }
    case MOUTH_O:
      ring(4.5f, 8.5f, 5.5f);
      break;
    default:
      break;
  }
}

}  // namespace pipo
