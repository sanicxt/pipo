#pragma once

// DisplayBackend for the host simulator: a real u8g2 full-frame buffer
// (SSD1306 128x64) with no I/O. Drawing mirrors U8g2DisplayBackend so
// overlays render the same as on the device. send_buffer() appends the
// frame to a file.

#include "pipo/display_backend.hpp"
#include "u8g2.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace pipo {

class SimDisplayBackend final : public DisplayBackend {
 public:
  explicit SimDisplayBackend(FILE* out) : out_(out) {
    u8g2_Setup_ssd1306_i2c_128x64_noname_f(&u8g2_, U8G2_R0, u8x8_byte_empty, u8x8_dummy_cb);
    u8g2_InitDisplay(&u8g2_);
    u8g2_SetBitmapMode(&u8g2_, 1);
    u8g2_SetDrawColor(&u8g2_, 1);
    u8g2_SetFont(&u8g2_, u8g2_font_6x10_tf);
  }

  bool init(const DisplayPanel&) override { return true; }
  int width() const override { return 128; }
  int height() const override { return 64; }
  void clear() override { u8g2_ClearBuffer(&u8g2_); }
  void send_buffer() override {
    if (out_) std::fwrite(u8g2_GetBufferPtr(&u8g2_), 1, 1024, out_);
    frames_++;
  }
  void set_contrast(uint8_t) override {}
  void set_color(uint8_t c) override { u8g2_SetDrawColor(&u8g2_, c); }
  void draw_pixel(int x, int y) override {
    if (x < 0 || x >= 128 || y < 0 || y >= 64) return;
    u8g2_DrawPixel(&u8g2_, x, y);
  }
  void draw_line(int x0, int y0, int x1, int y1) override {
    // u8g2 rejects off-screen pixels itself (unsigned compare).
    u8g2_DrawLine(&u8g2_, x0, y0, x1, y1);
  }
  void draw_hline(int x, int y, int w) override {
    if (y < 0 || y >= 64) return;
    if (x < 0) { w += x; x = 0; }
    if (x + w > 128) w = 128 - x;
    if (w > 0) u8g2_DrawHLine(&u8g2_, x, y, w);
  }
  void draw_vline(int x, int y, int h) override {
    if (x < 0 || x >= 128) return;
    if (y < 0) { h += y; y = 0; }
    if (y + h > 64) h = 64 - y;
    if (h > 0) u8g2_DrawVLine(&u8g2_, x, y, h);
  }
  void draw_box(int x, int y, int w, int h) override {
    draw_hline(x, y, w);
    draw_hline(x, y + h - 1, w);
    draw_vline(x, y, h);
    draw_vline(x + w - 1, y, h);
  }
  void draw_frame(int x, int y, int w, int h) override { draw_box(x, y, w, h); }
  void draw_rbox(int x, int y, int w, int h, int r) override { fill_rbox(x, y, w, h, r); }
  void draw_rframe(int x, int y, int w, int h, int r) override { u8g2_DrawRFrame(&u8g2_, x, y, w, h, r); }
  void draw_disc(int x, int y, int r) override { fill_circle(x, y, r); }
  void draw_circle(int x, int y, int r) override { u8g2_DrawCircle(&u8g2_, x, y, r, U8G2_DRAW_ALL); }
  void fill_box(int x, int y, int w, int h) override {
    if (w <= 0 || h <= 0) return;
    const int x1 = x + w - 1, y1 = y + h - 1;
    if (x1 < 0 || y1 < 0 || x >= 128 || y >= 64) return;
    const int cx = std::max(0, x), cy = std::max(0, y);
    const int cw = std::min(127, x1) - cx + 1, ch = std::min(63, y1) - cy + 1;
    if (cw > 0 && ch > 0) u8g2_DrawBox(&u8g2_, cx, cy, cw, ch);
  }
  void fill_rbox(int x, int y, int w, int h, int r) override {
    if (w <= 0 || h <= 0) return;
    const int max_r = std::min(w, h) / 2;
    if (r > max_r) r = max_r;
    if (r <= 0) { fill_box(x, y, w, h); return; }
    for (int iy = y + r; iy < y + h - r; ++iy) draw_hline(x, iy, w);
    for (int dy = 1; dy <= r; ++dy) {
      const int dx = static_cast<int>(std::round(std::sqrt(r * r - dy * dy)));
      draw_hline(x + r - dx, y + r - dy, (w - 2 * r) + 2 * dx);
      draw_hline(x + r - dx, y + h - 1 - r + dy, (w - 2 * r) + 2 * dx);
    }
  }
  void fill_circle(int x, int y, int r) override {
    if (r <= 0) return;
    draw_hline(x - r, y, 2 * r + 1);
    for (int dy = 1; dy <= r; ++dy) {
      const int dx = static_cast<int>(std::round(std::sqrt(r * r - dy * dy)));
      draw_hline(x - dx, y - dy, 2 * dx + 1);
      draw_hline(x - dx, y + dy, 2 * dx + 1);
    }
  }
  void fill_triangle(int x0, int y0, int x1, int y1, int x2, int y2) override {
    struct Pt { int x, y; } p[3] = {{x0, y0}, {x1, y1}, {x2, y2}};
    if (p[1].y < p[0].y) std::swap(p[0], p[1]);
    if (p[2].y < p[1].y) std::swap(p[1], p[2]);
    if (p[1].y < p[0].y) std::swap(p[0], p[1]);
    auto span = [&](int y, float a, float b) {
      if (y < 0 || y >= 64) return;
      if (a > b) std::swap(a, b);
      int xs = static_cast<int>(a + 0.5f), xe = static_cast<int>(b + 0.5f);
      if (xe < 0 || xs >= 128) return;
      xs = std::max(xs, 0);
      xe = std::min(xe, 127);
      if (xe >= xs) u8g2_DrawHLine(&u8g2_, xs, y, xe - xs + 1);
    };
    if (p[0].y == p[2].y) {
      span(p[0].y, std::min({p[0].x, p[1].x, p[2].x}), std::max({p[0].x, p[1].x, p[2].x}));
      return;
    }
    auto ix = [](const Pt& a, const Pt& b, int y) -> float {
      if (a.y == b.y) return static_cast<float>(a.x);
      return a.x + static_cast<float>(y - a.y) * (b.x - a.x) / static_cast<float>(b.y - a.y);
    };
    for (int y = p[0].y; y <= p[2].y; ++y) {
      if (y < p[1].y) span(y, ix(p[0], p[2], y), ix(p[0], p[1], y));
      else span(y, ix(p[0], p[2], y), ix(p[1], p[2], y));
    }
  }
  void fill_round_rect(int x, int y, int w, int h, int r) override { fill_rbox(x, y, w, h, r); }
  void set_font_small() override { u8g2_SetFont(&u8g2_, u8g2_font_6x10_tf); }
  void set_font_medium() override { u8g2_SetFont(&u8g2_, u8g2_font_8x13_tf); }
  void set_font_large() override { u8g2_SetFont(&u8g2_, u8g2_font_logisoso32_tf); }
  void draw_text(int x, int y, const char* t) override { u8g2_DrawStr(&u8g2_, x, y, t); }
  int text_width(const char* t) override { return u8g2_GetStrWidth(&u8g2_, t); }
  void draw_xbmp(int x, int y, int w, int h, const uint8_t* b) override {
    u8g2_DrawXBMP(&u8g2_, x, y, w, h, b);
  }
#ifndef SIM_OLD_ENGINE
  uint8_t* buffer() override { return u8g2_GetBufferPtr(&u8g2_); }
#endif

  int frames() const { return frames_; }

 private:
  u8g2_t u8g2_{};
  FILE* out_;
  int frames_ = 0;
};

}  // namespace pipo
