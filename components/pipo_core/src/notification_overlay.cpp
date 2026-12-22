#include "pipo/notification_overlay.hpp"
#include "pipo/display_backend.hpp"
#include "pipo/icons/icons.h"
#include "pipo/ui_screens.hpp"

#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>
#include <strings.h>

namespace pipo {

void to_font_charset(const char* in, char* out, size_t out_size) {
    if (out_size == 0) return;
    const auto* p = reinterpret_cast<const unsigned char*>(in);
    size_t n = 0;
    auto put = [&](const char* s) {
        while (*s != '\0' && n + 1 < out_size) out[n++] = *s++;
    };
    while (*p != 0 && n + 1 < out_size) {
        const unsigned char c = *p;
        if (c < 0x80) {
            out[n++] = static_cast<char>(c < 0x20 ? ' ' : c);
            ++p;
            continue;
        }
        // Decode one UTF-8 sequence; malformed bytes are skipped.
        int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        uint32_t cp = extra == 3 ? (c & 0x07U) : extra == 2 ? (c & 0x0FU) : (c & 0x1FU);
        ++p;
        if (extra == 0) continue;
        bool ok = true;
        for (int i = 0; i < extra; ++i) {
            if ((*p & 0xC0U) != 0x80U) {
                ok = false;
                break;
            }
            cp = (cp << 6) | (*p & 0x3FU);
            ++p;
        }
        if (!ok) continue;
        if (cp == 0xA0) {
            put(" ");
        } else if (cp < 0x100) {
            out[n++] = static_cast<char>(cp);  // the _tf fonts carry Latin-1
        } else if (cp == 0x2018 || cp == 0x2019 || cp == 0x2032) {
            put("'");
        } else if (cp == 0x201C || cp == 0x201D || cp == 0x2033) {
            put("\"");
        } else if (cp == 0x2013 || cp == 0x2014 || cp == 0x2212) {
            put("-");
        } else if (cp == 0x2026) {
            put("...");
        } else if (cp == 0x2022) {
            put("*");
        }
    }
    out[n] = '\0';
    // Dropped emoji leave double or trailing spaces behind.
    size_t w = 0;
    for (size_t r = 0; r < n; ++r) {
        if (out[r] == ' ' && (w == 0 || out[w - 1] == ' ')) continue;
        out[w++] = out[r];
    }
    while (w > 0 && out[w - 1] == ' ') --w;
    out[w] = '\0';
}

void NotificationOverlay::show_msg(const char* app_name, const char* text, const uint8_t* ic, uint32_t now,
                                   uint32_t dur) {
    type = NotificationType::kMessage;
    std::strncpy(app, app_name, sizeof(app) - 1);
    app[sizeof(app) - 1] = '\0';
    char clean[sizeof(body)];
    to_font_charset(text, clean, sizeof(clean));
    // "Sender: message" from Android; a colon further in is just text.
    const char* colon = std::strstr(clean, ": ");
    sender[0] = '\0';
    if (colon != nullptr && colon > clean && static_cast<size_t>(colon - clean) < sizeof(sender)) {
        std::memcpy(sender, clean, colon - clean);
        sender[colon - clean] = '\0';
        std::strncpy(body, colon + 2, sizeof(body) - 1);
    } else {
        std::strncpy(body, clean, sizeof(body) - 1);
    }
    body[sizeof(body) - 1] = '\0';
    icon = ic;
    started_ms = now;
    duration_ms = dur;
    active = true;
}

void NotificationOverlay::show_call(const char* caller, const uint8_t* ic, uint32_t now) {
    type = NotificationType::kCall;
    app[0] = '\0';
    to_font_charset(caller, sender, sizeof(sender));
    body[0] = '\0';
    icon = ic;
    started_ms = now;
    duration_ms = 0;
    active = true;
}

void NotificationOverlay::show_cal(const char* title, const char* when, const uint8_t* ic, uint32_t now,
                                   uint32_t dur) {
    type = NotificationType::kCalendar;
    app[0] = '\0';
    to_font_charset(title, sender, sizeof(sender));
    to_font_charset(when, body, sizeof(body));
    icon = ic;
    started_ms = now;
    duration_ms = dur;
    active = true;
}

void NotificationOverlay::end_call(uint32_t now) {
    if (!active || type != NotificationType::kCall) return;
    type = NotificationType::kCallEnded;
    started_ms = now;
    duration_ms = kCallEndedMs;
}

void NotificationOverlay::dismiss() {
    active = false;
    type = NotificationType::kMessage;
}

bool NotificationOverlay::expired(uint32_t now) const {
    if (type == NotificationType::kCall) return now - started_ms >= kCallTimeoutMs;
    return duration_ms > 0 && (now - started_ms) >= duration_ms;
}

const uint8_t* icon_for_app(const char* app_name) {
    std::string name = app_name;
    for (auto& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    if (name == "whatsapp") return pipo::icons::whatsapp;
    if (name == "discord") return pipo::icons::discord;
    if (name == "phone") return pipo::icons::phone;
    if (name == "telegram") return pipo::icons::telegram;
    if (name == "instagram") return pipo::icons::instagram;
    if (name == "email" || name == "mail") return pipo::icons::email;
    if (name == "facebook") return pipo::icons::facebook;
    if (name == "messenger") return pipo::icons::facebook_messenger;
    if (name == "spotify") return pipo::icons::spotify;
    if (name == "github") return pipo::icons::github;
    if (name == "linkedin") return pipo::icons::linkedin;
    if (name == "youtube") return pipo::icons::youtube;
    if (name == "tiktok") return pipo::icons::tiktok;
    if (name == "twitter" || name == "x") return pipo::icons::twitter;
    if (name == "reddit") return pipo::icons::reddit;
    if (name == "notion") return pipo::icons::notion;
    if (name == "mochi") return pipo::icons::mochi;
    if (name == "clock" || name == "alarm") return pipo::icons::clock;
    if (name == "calendar" || name == "cal" || name == "event") return pipo::icons::calendar;
    if (name == "settings") return pipo::icons::settings;
    if (name == "sleep") return pipo::icons::sleep;
    return pipo::icons::notification;
}


namespace {

// The phone sends icon names; show them the way the apps spell themselves.
const char* app_label(const char* name) {
    static const struct { const char* key; const char* label; } kNames[] = {
        {"whatsapp", "WhatsApp"}, {"discord", "Discord"},   {"telegram", "Telegram"}, {"instagram", "Instagram"},
        {"email", "Mail"},        {"mail", "Mail"},         {"facebook", "Facebook"}, {"messenger", "Messenger"},
        {"spotify", "Spotify"},   {"github", "GitHub"},     {"linkedin", "LinkedIn"}, {"youtube", "YouTube"},
        {"tiktok", "TikTok"},     {"twitter", "X"},         {"x", "X"},               {"reddit", "Reddit"},
        {"notion", "Notion"},     {"mochi", "Pipo"},        {"clock", "Clock"},       {"alarm", "Alarm"},
        {"calendar", "Calendar"}, {"phone", "Phone"},       {"settings", "Settings"},
    };
    for (const auto& e : kNames) {
        if (strcasecmp(name, e.key) == 0) return e.label;
    }
    return name[0] != '\0' ? name : "Notification";
}

}  // namespace

void draw_notification(DisplayBackend& disp, const NotificationOverlay& n, uint32_t now, const char* clock) {
    ui::NoticeView v;
    v.icon = n.icon;
    v.sender = n.sender;
    v.text = n.body;
    v.clock = clock != nullptr ? clock : "";
    v.elapsed_ms = now - n.started_ms;
    v.duration_ms = n.duration_ms;
    switch (n.type) {
        case NotificationType::kMessage:
            v.kind = ui::NoticeKind::kMessage;
            v.label = app_label(n.app);
            break;
        case NotificationType::kCalendar:
            v.kind = ui::NoticeKind::kEvent;
            v.label = "up next";
            break;
        case NotificationType::kCall:
            v.kind = ui::NoticeKind::kCall;
            v.label = "calling";
            break;
        case NotificationType::kCallEnded:
            v.kind = ui::NoticeKind::kCallEnded;
            v.label = "call ended";
            break;
    }
    ui::draw_notice(disp, v);
}

}  // namespace pipo
