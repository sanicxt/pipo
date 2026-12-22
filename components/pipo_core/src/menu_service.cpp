#include "pipo/menu_service.hpp"
#include "pipo/ui_screens.hpp"

namespace pipo {

void MenuService::on_short_press(uint32_t now_ms) {
  if (open_) {
    cursor_ = (cursor_ + 1) % 2;
    last_activity_ms_ = now_ms;
  }
}

void MenuService::on_long_press(uint32_t now_ms) {
  if (!open_) {
    open_ = true;
    last_activity_ms_ = now_ms;
    opened_ms_ = now_ms;
    last_draw_ms_ = now_ms;
    cursor_ = 0; // Default to Power Off
    cursor_pos_ = 0.0f;
  } else {
    if (cursor_ == 0) {
      pending_ = MenuAction::kPowerOff;
    } else {
      pending_ = MenuAction::kToggleMode;
    }
    open_ = false;
  }
}

MenuAction MenuService::consume_action() {
  MenuAction act = pending_;
  pending_ = MenuAction::kNone;
  return act;
}

bool MenuService::is_open() const { return open_; }

void MenuService::close() {
  open_ = false;
  pending_ = MenuAction::kNone;
}

void MenuService::draw(DisplayBackend &display, bool currently_clock_mode, uint32_t now_ms) {
  if (!open_) return;
  // Ease the highlight towards the cursor; frame-rate independent.
  const float dt = static_cast<float>(now_ms - last_draw_ms_) * 0.001f;
  last_draw_ms_ = now_ms;
  const float k = dt * 14.0f > 1.0f ? 1.0f : dt * 14.0f;
  cursor_pos_ += (static_cast<float>(cursor_) - cursor_pos_) * k;

  ui::MenuView v;
  v.cursor = cursor_;
  v.cursor_pos = cursor_pos_;
  v.clock_mode = currently_clock_mode;
  v.open_elapsed_ms = now_ms - opened_ms_;
  v.now_ms = now_ms;
  ui::draw_menu(display, v);
}

} // namespace pipo
