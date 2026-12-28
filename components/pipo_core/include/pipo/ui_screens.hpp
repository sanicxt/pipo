#pragma once

// Boot, sleep, menu, clock, notice, update and calibration screens. Pure
// drawing on a DisplayBackend (no ESP-IDF calls), so tools/face_sim can
// render them on the host.
//
// Every screen has Pipo in it, drawn from the face engine's own looks
// (draw_little_face), so the bot is one character everywhere.

#include "pipo/display_backend.hpp"

#include <cstdint>

namespace pipo::ui {

// The eye style every screen draws Pipo with (see EyeStyle).
void set_eye_style(int index);

enum class BootMood : uint8_t {
    kSleepy,    // dozing, z's floating up
    kYawn,      // one big yawn and a stretch
    kAwake,     // wide awake, glancing around
    kFocus,     // concentrating, tongue out (gyro calibration)
    kLookDown,  // looking at the hint text (press the touch pad)
    kHappy,     // hopping, with floating hearts
    kWorried,   // something is missing
};

// Pipo waking up while the hardware comes up. Holds a little animation state
// (springs), so call frame() at ~30 fps while waiting.
class BootScreen {
  public:
    // A new status types itself out.
    void set(int progress_pct, const char* status, BootMood mood);
    void frame(DisplayBackend& d, uint32_t now_ms);

  private:
    int target_pct_ = 0;
    char status_[32] = "";
    bool status_changed_ = false;
    uint32_t status_since_ms_ = 0;
    BootMood mood_ = BootMood::kSleepy;
    uint32_t mood_since_ms_ = 0;
    bool mood_changed_ = false;
    bool started_ = false;
    uint32_t last_ms_ = 0;
    float shown_pct_ = 0.0f;
};

// Pipo dozing off before deep sleep: heavy lids, a yawn, nodding off, a
// startled jerk awake, then the blanket comes up and the panel fades out.
class SleepScreen {
  public:
    void begin(uint32_t now_ms) { start_ms_ = now_ms; }
    // Draws one frame; false once the animation has finished.
    bool frame(DisplayBackend& d, uint32_t now_ms);
    // 0-1 panel brightness for the fade at the end.
    float brightness(uint32_t now_ms) const;
    static constexpr uint32_t kDurationMs = 4200;

  private:
    uint32_t start_ms_ = 0;
};

struct MenuView {
    int cursor = 0;            // 0 = sleep, 1 = clock/face toggle
    float cursor_pos = 0.0f;   // eased cursor, for the sliding highlight
    bool clock_mode = false;   // the toggle then offers "face"
    uint32_t open_elapsed_ms = 0;
    uint32_t now_ms = 0;
};
void draw_menu(DisplayBackend& d, const MenuView& v);

struct ClockView {
    bool has_time = false;
    int hour = 0;      // 0-23
    int minute = 0;
    int second = 0;    // Pipo strolls along the bottom once a minute
    bool use_24h = true;
    int weekday = 0;   // 0 = Sunday
    int month = 0;     // 0 = January
    int mday = 1;
    int battery_bars = -1;  // 0-4, -1 hides the gauge
    bool ble_connected = false;
};
void draw_clock(DisplayBackend& d, const ClockView& v);

enum class NoticeKind : uint8_t {
    kMessage,     // header + card with sender and wrapped text
    kEvent,       // same card, event title and when
    kCall,        // Pipo buzzing along with the ring
    kCallEnded,   // a happy goodbye before the screen closes
};

struct NoticeView {
    NoticeKind kind = NoticeKind::kMessage;
    const uint8_t* icon = nullptr;  // 16x16 XBM, app icon
    const char* label = "";         // header: app name or what is happening
    const char* sender = "";        // bold first line (sender, event, caller)
    const char* text = "";          // body, already in the font's charset
    const char* clock = "";         // "14:37", or "" without a synced time
    uint32_t elapsed_ms = 0;
    uint32_t duration_ms = 0;       // 0: until dismissed (no countdown)
};
// Draws on top of a cleared buffer; the caller sends it.
void draw_notice(DisplayBackend& d, const NoticeView& v);

// The screens below clear and send the buffer themselves.

// Pipo eating an update bit by bit.
struct UpdateView {
    enum State : uint8_t { kEating, kDone, kFailed } state = kEating;
    int percent = 0;
    const char* detail = "";  // "480/1160 KB", or why it failed
};
void draw_update(DisplayBackend& d, const UpdateView& v, uint32_t now_ms);

// Teaching Pipo a gesture: "show me a pat!". progress 0-1, done = learnt.
void draw_practice(DisplayBackend& d, const char* gesture, bool started, float progress, bool done, uint32_t now_ms);

// Asks for a tap on the head before something private or risky happens.
// `left` is the time remaining, 1 -> 0.
void draw_confirm(DisplayBackend& d, const char* what, float left, uint32_t now_ms);

// Shown for a moment before sleeping off a brownout.
void draw_low_power(DisplayBackend& d);

}  // namespace pipo::ui
