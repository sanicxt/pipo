#pragma once

#include <cstdint>
#include <cstring>

namespace pipo {

class DisplayBackend;

enum class NotificationType : uint8_t {
    kMessage,
    kCall,
    kCallEnded,  // short goodbye after notify:call:end
    kCalendar,
};

// What the notification screen shows. Strings are stored already converted
// to the OLED font's charset (see to_font_charset).
struct NotificationOverlay {
    // A call that never gets its notify:call:end (phone out of range, app
    // killed) must not hold the screen forever.
    static constexpr uint32_t kCallTimeoutMs = 60000;
    static constexpr uint32_t kCallEndedMs = 1400;

    NotificationType type = NotificationType::kMessage;
    char app[24] = {};      // icon name sent by the phone ("whatsapp")
    char sender[40] = {};   // sender, caller or event title
    char body[128] = {};
    const uint8_t* icon = nullptr;
    uint32_t started_ms = 0;
    uint32_t duration_ms = 5000;
    bool active = false;

    // `text` is "Sender: message" (Android's format) or just a message.
    void show_msg(const char* app_name, const char* text, const uint8_t* ic, uint32_t now, uint32_t dur);
    void show_call(const char* caller, const uint8_t* ic, uint32_t now);
    void show_cal(const char* title, const char* when, const uint8_t* ic, uint32_t now, uint32_t dur);
    // Answered or hung up: a short goodbye, then the screen closes.
    void end_call(uint32_t now);
    void dismiss();
    bool expired(uint32_t now) const;
};

// `clock` is the wall time to show ("14:37"), or "" when it is not known.
void draw_notification(DisplayBackend& disp, const NotificationOverlay& n, uint32_t now, const char* clock = "");

const uint8_t* icon_for_app(const char* app_name);

// UTF-8 to the fonts' Latin-1 glyphs: accented letters map 1:1, common
// punctuation (curly quotes, dashes, the ellipsis Android adds when it
// shortens text) becomes ASCII, anything else (emoji) is dropped.
void to_font_charset(const char* in, char* out, size_t out_size);

}  // namespace pipo
