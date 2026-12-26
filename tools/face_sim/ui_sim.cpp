// Renders the boot, sleep, menu, clock and notification screens on the host.
//
//   build/face_sim/ui_sim <boot|sleep|menu|clock|notify> out.bin
//   python3 tools/face_sim/render.py out.bin out
//
// Frames are 33 ms apart, like the device main loop.

#include "pipo/notification_overlay.hpp"
#include "pipo/ui_screens.hpp"
#include "sim_backend.hpp"

#include <cmath>
#include <cstdio>
#include <string>

using namespace pipo;

namespace {

constexpr uint32_t kFrameMs = 33;

void boot(SimDisplayBackend& d) {
    ui::BootScreen s;
    uint32_t t = 0;
    auto run = [&](uint32_t ms) {
        for (uint32_t end = t + ms; t < end; t += kFrameMs) s.frame(d, t);
    };
    // Same order and timings as Application::start().
    s.set(3, "mmh...", ui::BootMood::kSleepy);
    run(800);
    s.set(6, "", ui::BootMood::kYawn);
    run(800);
    s.set(8, "oh! hi hi", ui::BootMood::kAwake);
    run(450);
    for (int pct = 0; pct <= 100; pct += 4) {
        s.set(10 + pct * 45 / 100, "hold me still~", ui::BootMood::kFocus);
        run(66);
    }
    s.set(58, "boop my head!", ui::BootMood::kLookDown);
    run(1000);
    s.set(62, "eep! found you", ui::BootMood::kHappy);
    run(500);
    s.set(85, "what time is it?", ui::BootMood::kAwake);
    run(600);
    s.set(92, "no wifi, oh well", ui::BootMood::kWorried);
    run(700);
    s.set(100, "hiii!", ui::BootMood::kHappy);
    run(1100);
}

void sleep(SimDisplayBackend& d) {
    ui::SleepScreen s;
    s.begin(36, 36, 10, 8, 0);  // dashboard default eye size
    for (uint32_t t = 0; s.frame(d, t); t += kFrameMs) {
    }
}

void menu(SimDisplayBackend& d) {
    float pos = 0.0f;
    int cursor = 0;
    for (uint32_t t = 0; t < 3600; t += kFrameMs) {
        if (t == 1188 || t == 2376) cursor = 1 - cursor;
        pos += (static_cast<float>(cursor) - pos) * 0.35f;
        ui::MenuView v;
        v.cursor = cursor;
        v.cursor_pos = pos;
        v.clock_mode = t > 2400;
        v.open_elapsed_ms = t;
        v.now_ms = t;
        d.clear();
        ui::draw_menu(d, v);
        d.send_buffer();
    }
}

void clock(SimDisplayBackend& d) {
    struct Case { int h, m; bool h24; int bat; bool ble; bool has_time; };
    const Case cases[] = {
        {14, 37, true, 3, true, true},    // afternoon
        {9, 5, false, 4, false, true},    // 12 h
        {12, 0, true, 2, true, true},     // noon
        {16, 20, true, 0, true, true},    // empty battery
        {23, 48, true, 1, false, true},   // no link
        {0, 0, true, -1, false, false},   // no time yet, no battery
    };
    for (const Case& c : cases) {
        for (uint32_t t = 0; t < 2000; t += kFrameMs) {
            ui::ClockView v;
            v.has_time = c.has_time;
            v.hour = c.h;
            v.minute = c.m;
            v.use_24h = c.h24;
            v.colon_on = (t / 1000) % 2 == 0;
            v.weekday = 1;
            v.month = 11;
            v.mday = 14;
            v.battery_bars = c.bat;
            v.ble_connected = c.ble;
            ui::draw_clock(d, v);
        }
    }
}

// A message, a long message, a call (answered after a while) and a
// calendar event, each shown the way the main loop draws the overlay.
void notify(SimDisplayBackend& d) {
    NotificationOverlay n;
    uint32_t t = 0;
    auto run = [&](uint32_t ms) {
        for (uint32_t end = t + ms; t < end && n.active; t += kFrameMs) {
            if (n.expired(t)) n.dismiss();
            if (!n.active) break;
            d.clear();
            draw_notification(d, n, t, "14:37");
            d.send_buffer();
        }
    };
    n.show_msg("whatsapp", "Mom: Dinner is ready, come down!", icon_for_app("whatsapp"), t, 5000);
    run(5000);
    n.show_msg("discord",
               "Alex: did you see the new build? the face looks so much better now, the eyes "
               "\xE2\x80\x9Cpop\xE2\x80\x9D and the caf\xC3\xA9 demo is done \xF0\x9F\x8E\x89 \xE2\x80\xA6",
               icon_for_app("discord"), t, 6000);
    run(6000);
    n.show_msg("email", "Your package has shipped", icon_for_app("email"), t, 3000);
    run(3000);
    n.show_call("Bestie", icon_for_app("phone"), t);
    run(4200);
    n.end_call(t);
    run(2000);
    n.show_call("Dr. Alexandra Montgomery-Smith", icon_for_app("whatsapp"), t);
    run(4000);
    n.end_call(t);
    run(2000);
    n.show_cal("Design review", "Today 15:30 - Room 4B", icon_for_app("calendar"), t, 4000);
    run(4000);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s <boot|sleep|menu|clock|notify> <out.bin>\n", argv[0]);
        return 1;
    }
    FILE* out = std::fopen(argv[2], "wb");
    if (!out) return 1;
    SimDisplayBackend d(out);
    const std::string which = argv[1];
    if (which == "boot") boot(d);
    else if (which == "menu") menu(d);
    else if (which == "sleep") sleep(d);
    else if (which == "clock") clock(d);
    else if (which == "notify") notify(d);
    else {
        std::fprintf(stderr, "unknown screen\n");
        return 1;
    }
    std::fclose(out);
    std::printf("%d frames\n", d.frames());
    return 0;
}
