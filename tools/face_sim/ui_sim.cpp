// Renders the boot, sleep, menu, clock and notification screens on the host.
//
//   build/face_sim/ui_sim <boot|sleep|menu|clock|notify|misc> out.bin
//   python3 tools/face_sim/render.py out.bin out
//
// Frames are 33 ms apart, like the device main loop.

#include "pipo/notification_overlay.hpp"
#include "pipo/ui_screens.hpp"
#include "sim_backend.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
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
    s.set(3, "five more minutes...", ui::BootMood::kSleepy);
    run(1100);
    s.set(6, "*yaaawn*", ui::BootMood::kYawn);
    run(800);
    s.set(8, "oh! I'm up!", ui::BootMood::kAwake);
    run(700);
    for (int pct = 0; pct <= 100; pct += 4) {
        s.set(10 + pct * 45 / 100, "keep me still, shh...", ui::BootMood::kFocus);
        run(66);
    }
    s.set(58, "boop my head!", ui::BootMood::kLookDown);
    run(1200);
    s.set(62, "hehe, that tickles!", ui::BootMood::kHappy);
    run(900);
    s.set(75, "do re mi~", ui::BootMood::kHappy);
    run(600);
    s.set(85, "asking for the time", ui::BootMood::kLookDown);
    run(2500);  // as long as the WiFi sync takes
    s.set(92, "right on time!", ui::BootMood::kHappy);
    run(900);
    s.set(100, "good morning!", ui::BootMood::kHappy);
    run(1500);
    // What it says when something is missing.
    s.set(55, "no motion sensor", ui::BootMood::kWorried);
    run(900);
    s.set(92, "no wifi, that's ok", ui::BootMood::kWorried);
    run(900);
}

void sleep(SimDisplayBackend& d) {
    ui::SleepScreen s;
    s.begin(0);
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
            v.second = static_cast<int>((t / 33 * 3 / 5) % 60);  // sped up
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

// Eating an update, then done, then a failed one; the head-tap request, a
// practice round and the low-power note.
void misc(SimDisplayBackend& d) {
    uint32_t t = 0;
    for (; t < 3000; t += kFrameMs) {
        char kb[24];
        std::snprintf(kb, sizeof(kb), "%u/1160 KB", static_cast<unsigned>(t * 1160 / 3000));
        ui::draw_update(d, {ui::UpdateView::kEating, static_cast<int>(t / 30), kb}, t);
    }
    for (; t < 4500; t += kFrameMs) ui::draw_update(d, {ui::UpdateView::kDone, 100, "waking up again"}, t);
    for (; t < 6000; t += kFrameMs) ui::draw_update(d, {ui::UpdateView::kFailed, 0, "Missing data!"}, t);
    for (; t < 8500; t += kFrameMs) ui::draw_confirm(d, "to update", 1.0f - (t - 6000) / 2500.0f, t);
    for (; t < 11000; t += kFrameMs) {
        const float k = (t - 8500) / 2500.0f;
        ui::draw_practice(d, "pat", k > 0.25f, k, k > 0.75f, t);
    }
    for (; t < 12000; t += kFrameMs) ui::draw_low_power(d);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s <boot|sleep|menu|clock|notify|misc> <out.bin> [eye style 0-2]\n", argv[0]);
        return 1;
    }
    FILE* out = std::fopen(argv[2], "wb");
    if (!out) return 1;
    SimDisplayBackend d(out);
    const std::string which = argv[1];
    if (argc > 3) ui::set_eye_style(std::atoi(argv[3]));
    if (which == "boot") boot(d);
    else if (which == "menu") menu(d);
    else if (which == "sleep") sleep(d);
    else if (which == "clock") clock(d);
    else if (which == "notify") notify(d);
    else if (which == "misc") misc(d);
    else {
        std::fprintf(stderr, "unknown screen\n");
        return 1;
    }
    std::fclose(out);
    std::printf("%d frames\n", d.frames());
    return 0;
}
