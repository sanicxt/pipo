#include "pipo/face_raster.hpp"

#include <cmath>

namespace pipo {

namespace {

constexpr int kCircleSegs = 24;

// Unit circle, 24 segments (15 degrees). Built once on first use.
const Vec2* unit_circle() {
  static Vec2 table[kCircleSegs];
  static bool ready = false;
  if (!ready) {
    for (int i = 0; i < kCircleSegs; ++i) {
      const float a = 6.2831853f * static_cast<float>(i) / kCircleSegs;
      table[i] = Vec2{std::cos(a), std::sin(a)};
    }
    ready = true;
  }
  return table;
}

constexpr uint8_t kBayer[4][4] = {
    {0, 8, 2, 10},
    {12, 4, 14, 6},
    {3, 11, 1, 9},
    {15, 7, 13, 5},
};

inline int32_t to_q8(float v) {
  // Clamp to keep products inside 64-bit maths and away from overflow.
  if (v > 4000.0f) v = 4000.0f;
  if (v < -4000.0f) v = -4000.0f;
  return static_cast<int32_t>(std::floor(v * 256.0f + 0.5f));
}

}  // namespace

void Path::ellipse(float cx, float cy, float rx, float ry, bool reverse) {
  const Vec2* u = unit_circle();
  for (int i = 0; i < kCircleSegs; ++i) {
    const Vec2& p = u[reverse ? (kCircleSegs - i) % kCircleSegs : i];
    add(cx + p.x * rx, cy + p.y * ry);
  }
  close_contour();
}

void Path::circle(float cx, float cy, float r, bool reverse) {
  ellipse(cx, cy, r, r, reverse);
}

void Path::rrect(float x, float y, float w, float h, float r, bool reverse) {
  if (w <= 0.0f || h <= 0.0f) return;
  const float maxr = (w < h ? w : h) * 0.5f;
  if (r > maxr) r = maxr;
  if (r < 0.0f) r = 0.0f;
  // Corner centres, clockwise on screen starting top-left.
  const float cxs[4] = {x + r, x + w - r, x + w - r, x + r};
  const float cys[4] = {y + r, y + r, y + h - r, y + h - r};
  // Each corner sweeps 90 degrees; start angles 180, 270, 0, 90.
  const int start_idx[4] = {12, 18, 0, 6};
  const Vec2* u = unit_circle();
  Vec2 tmp[4 * 7];
  int t = 0;
  for (int c = 0; c < 4; ++c) {
    if (r < 0.5f) {
      tmp[t++] = Vec2{cxs[c], cys[c]};
      continue;
    }
    for (int k = 0; k <= 6; ++k) {
      const Vec2& p = u[(start_idx[c] + k) % kCircleSegs];
      tmp[t++] = Vec2{cxs[c] + p.x * r, cys[c] + p.y * r};
    }
  }
  if (reverse) {
    for (int i = t - 1; i >= 0; --i) add(tmp[i].x, tmp[i].y);
  } else {
    for (int i = 0; i < t; ++i) add(tmp[i].x, tmp[i].y);
  }
  close_contour();
}

void Path::stroke(const Vec2* line, int count, float width) {
  if (count < 2) return;
  const float hw = width * 0.5f;
  Vec2 normals[32];
  if (count > 32) count = 32;
  for (int i = 0; i < count; ++i) {
    const Vec2& a = line[i > 0 ? i - 1 : 0];
    const Vec2& b = line[i < count - 1 ? i + 1 : count - 1];
    float dx = b.x - a.x;
    float dy = b.y - a.y;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len < 1e-4f) {
      normals[i] = Vec2{0.0f, -1.0f};
    } else {
      normals[i] = Vec2{-dy / len, dx / len};
    }
  }
  for (int i = 0; i < count; ++i) {
    add(line[i].x + normals[i].x * hw, line[i].y + normals[i].y * hw);
  }
  for (int i = count - 1; i >= 0; --i) {
    add(line[i].x - normals[i].x * hw, line[i].y - normals[i].y * hw);
  }
  close_contour();
}

void Path::vstroke(const Vec2* line, int count, float thickness) {
  if (count < 2) return;
  for (int i = 0; i < count; ++i) add(line[i].x, line[i].y);
  for (int i = count - 1; i >= 0; --i) add(line[i].x, line[i].y + thickness);
  close_contour();
}

void Path::bounds(float& x0, float& y0, float& x1, float& y1) const {
  if (n == 0) {
    x0 = y0 = x1 = y1 = 0.0f;
    return;
  }
  x0 = x1 = pts[0].x;
  y0 = y1 = pts[0].y;
  for (int i = 1; i < n; ++i) {
    if (pts[i].x < x0) x0 = pts[i].x;
    if (pts[i].x > x1) x1 = pts[i].x;
    if (pts[i].y < y0) y0 = pts[i].y;
    if (pts[i].y > y1) y1 = pts[i].y;
  }
}

void Canvas::span(int y, int x0, int x1, Fill mode) {
  if (y < 0 || y >= h_) return;
  if (x0 < 0) x0 = 0;
  if (x1 > w_) x1 = w_;
  if (x0 >= x1) return;
  uint8_t* row = buf_ + (y >> 3) * w_;
  const uint8_t mask = static_cast<uint8_t>(1u << (y & 7));
  switch (mode) {
    case Fill::kSolid:
      for (int x = x0; x < x1; ++x) row[x] |= mask;
      break;
    case Fill::kClear: {
      const uint8_t inv = static_cast<uint8_t>(~mask);
      for (int x = x0; x < x1; ++x) row[x] &= inv;
      break;
    }
    default: {
      const uint8_t level = mode == Fill::kDither25 ? 4 : (mode == Fill::kDither50 ? 8 : 12);
      const uint8_t* bayer = kBayer[y & 3];
      for (int x = x0; x < x1; ++x) {
        if (bayer[x & 3] < level) row[x] |= mask;
      }
      break;
    }
  }
}

void Canvas::fill(const Path& path, Fill mode) {
  if (buf_ == nullptr || path.nc == 0) return;

  // Build the edge list (horizontal edges are skipped).
  int ne = 0;
  int32_t ymin = INT32_MAX;
  int32_t ymax = INT32_MIN;
  int start = 0;
  for (int c = 0; c < path.nc; ++c) {
    const int end = path.ends[c];
    for (int i = start; i < end; ++i) {
      const Vec2& p0 = path.pts[i];
      const Vec2& p1 = path.pts[(i + 1 < end) ? i + 1 : start];
      int32_t x0 = to_q8(p0.x), y0 = to_q8(p0.y);
      int32_t x1 = to_q8(p1.x), y1 = to_q8(p1.y);
      if (y0 == y1) continue;
      int8_t dir = 1;
      if (y0 > y1) {
        int32_t t = x0; x0 = x1; x1 = t;
        t = y0; y0 = y1; y1 = t;
        dir = -1;
      }
      if (ne >= kMaxEdges) break;
      Edge& e = edges_[ne++];
      e.ya = y0;
      e.yb = y1;
      e.xa = x0;
      e.slope = static_cast<int32_t>((static_cast<int64_t>(x1 - x0) << 16) / (y1 - y0));
      e.dir = dir;
      if (y0 < ymin) ymin = y0;
      if (y1 > ymax) ymax = y1;
    }
    start = end;
  }
  if (ne == 0) return;

  // Rows whose pixel centre (y + 0.5) lies inside [ymin, ymax).
  int row0 = (ymin - 128 + 255) >> 8;
  int row1 = (ymax - 128 + 255) >> 8;  // exclusive
  if (row0 < 0) row0 = 0;
  if (row1 > h_) row1 = h_;

  // Edges sorted by top y, so each row only looks at the edges that span
  // it (the active list) instead of the whole outline.
  uint8_t order[kMaxEdges];
  for (int i = 0; i < ne; ++i) {
    int j = i;
    while (j > 0 && edges_[order[j - 1]].ya > edges_[i].ya) {
      order[j] = order[j - 1];
      --j;
    }
    order[j] = static_cast<uint8_t>(i);
  }
  uint8_t active[kMaxEdges];
  int na = 0;
  int next = 0;

  struct Crossing {
    int32_t x;
    int8_t dir;
  };
  Crossing xs[48];

  for (int row = row0; row < row1; ++row) {
    const int32_t yc = (row << 8) + 128;
    while (next < ne && edges_[order[next]].ya <= yc) active[na++] = order[next++];
    int keep = 0;
    for (int k = 0; k < na; ++k) {
      if (edges_[active[k]].yb > yc) active[keep++] = active[k];
    }
    na = keep;

    int nx = 0;
    for (int k = 0; k < na && nx < 48; ++k) {
      const Edge& e = edges_[active[k]];
      const int32_t x = e.xa + static_cast<int32_t>((static_cast<int64_t>(yc - e.ya) * e.slope) >> 16);
      // Insertion sort by x.
      int j = nx++;
      while (j > 0 && xs[j - 1].x > x) {
        xs[j] = xs[j - 1];
        --j;
      }
      xs[j] = Crossing{x, e.dir};
    }
    int winding = 0;
    int32_t left = 0;
    for (int i = 0; i < nx; ++i) {
      const int prev = winding;
      winding += xs[i].dir;
      if (prev == 0 && winding != 0) {
        left = xs[i].x;
      } else if (prev != 0 && winding == 0) {
        // Pixels whose centre x + 0.5 lies in [left, right).
        const int px0 = (left - 128 + 255) >> 8;
        const int px1 = (xs[i].x - 128 + 255) >> 8;
        span(row, px0, px1, mode);
      }
    }
  }
}

}  // namespace pipo
