#pragma once

// Boot, menu and clock screens. Pure drawing on a DisplayBackend (no ESP-IDF
// calls), so tools/face_sim can render them on the host.
//
// Every screen shows Pipo's own eyes (the white rounded eyes of the face
// engine) so the bot reads as one character everywhere.

#include "pipo/display_backend.hpp"

#include <cstdint>

namespace pipo::ui {

enum class BootMood : uint8_t {
    kSleepy,    // eyes closed, z's floating up
    kYawn,      // eyes squeezed shut, little "o" mouth, a stretch upwards
    kAwake,     // open, blinking, glancing around
    kFocus,     // narrowed, swaying side to side (gyro calibration)
    kLookDown,  // looking at the hint text (press the touch pad)
    kHappy,     // ^^ eyes, blush and floating hearts
    kWorried,   // something is missing
};

// Pipo waking up while the hardware comes up. Holds a little animation state
// (springs), so call frame() at ~30 fps while waiting.
class BootScreen {
  public:
    void set(int progress_pct, const char* status, BootMood mood);
    void frame(DisplayBackend& d, uint32_t now_ms);

  private:
    int target_pct_ = 0;
    const char* status_ = "";
    BootMood mood_ = BootMood::kSleepy;
    uint32_t mood_since_ms_ = 0;
    bool mood_changed_ = false;
    bool started_ = false;
    uint32_t last_ms_ = 0;
    float shown_pct_ = 0.0f;
    float open_ = 0.0f;
    float look_x_ = 0.0f;
    float look_y_ = 0.0f;
    float hop_ = 0.0f;
    float hop_v_ = 0.0f;
};

// Pipo dozing off before deep sleep: heavy lids, a yawn, nodding off, a
// startled jerk awake, eyes closing for good, z's, then the panel fades out.
class SleepScreen {
  public:
    // Eye geometry of the face being replaced, so the hand-over is seamless.
    void begin(int eye_w, int eye_h, int gap, int radius, uint32_t now_ms);
    // Draws one frame; false once the animation has finished.
    bool frame(DisplayBackend& d, uint32_t now_ms);
    // 0-1 panel brightness for the fade at the end.
    float brightness(uint32_t now_ms) const;
    static constexpr uint32_t kDurationMs = 3600;

  private:
    int w_ = 36;
    int h_ = 36;
    int gap_ = 10;
    int r_ = 8;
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
    bool colon_on = true;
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

}  // namespace pipo::ui
