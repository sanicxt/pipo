#pragma once

#include <cstdint>

namespace pipo {

struct Vec2 {
  float x;
  float y;
};

// Fill modes. Dither levels use a 4x4 Bayer matrix, which stands in for
// shading on a 1-bit display. "Set" modes only turn pixels on.
enum class Fill : uint8_t {
  kSolid,
  kClear,
  kDither25,
  kDither50,
  kDither75,
};

// Float outline made of one or more closed contours. Filled with the
// nonzero winding rule, so holes need the opposite orientation (the
// helpers take a `reverse` flag for that).
struct Path {
  // Largest user: a deformed eye, capped at 88 points (face_shapes.cpp).
  static constexpr int kMaxPoints = 96;
  static constexpr int kMaxContours = 8;

  Vec2 pts[kMaxPoints];
  uint16_t ends[kMaxContours];
  int n = 0;
  int nc = 0;

  void clear() {
    n = 0;
    nc = 0;
  }
  void add(float x, float y) {
    if (n < kMaxPoints) pts[n++] = Vec2{x, y};
  }
  // Closes the contour started after the previous close_contour().
  void close_contour() {
    const int start = nc > 0 ? ends[nc - 1] : 0;
    if (n - start < 3) {
      n = start;  // degenerate, drop it
      return;
    }
    if (nc < kMaxContours) ends[nc++] = static_cast<uint16_t>(n);
  }

  void translate(float dx, float dy) {
    for (int i = 0; i < n; ++i) {
      pts[i].x += dx;
      pts[i].y += dy;
    }
  }

  // Shape helpers. Coordinates are pixel-edge based: a box from x=10 to
  // x=14 covers pixels 10..13, matching u8g2's fill_box(10, y, 4, h).
  void circle(float cx, float cy, float r, bool reverse = false);
  void ellipse(float cx, float cy, float rx, float ry, bool reverse = false);
  void rrect(float x, float y, float w, float h, float r, bool reverse = false);
  // Thick polyline: centreline points offset by +/- width/2 along normals.
  void stroke(const Vec2* line, int count, float width);
  // Polyline thickened straight down (constant vertical thickness), which
  // matches how the original renderer drew smiles and frowns.
  void vstroke(const Vec2* line, int count, float thickness);

  // Bounds of all points.
  void bounds(float& x0, float& y0, float& x1, float& y1) const;
};

// Rasteriser that writes straight into a u8g2 full-frame buffer
// (vertical_top_lsb layout: byte = 8 vertical pixels, LSB on top), which
// both SSD1306 and SH1106 use. Edge maths is 24.8 fixed point.
class Canvas {
 public:
  void bind(uint8_t* buffer, int width, int height) {
    buf_ = buffer;
    w_ = width;
    h_ = height;
  }
  bool valid() const { return buf_ != nullptr; }
  int width() const { return w_; }
  int height() const { return h_; }

  void fill(const Path& path, Fill mode);
  // Pixels x in [x0, x1) on row y.
  void span(int y, int x0, int x1, Fill mode);

 private:
  struct Edge {
    int32_t ya;  // Q8, top
    int32_t yb;  // Q8, bottom (exclusive)
    int32_t xa;  // Q8, x at ya
    int32_t slope;  // Q16 dx/dy
    int8_t dir;
  };
  static constexpr int kMaxEdges = Path::kMaxPoints;
  Edge edges_[kMaxEdges];
  uint8_t* buf_ = nullptr;
  int w_ = 128;
  int h_ = 64;
};

}  // namespace pipo
