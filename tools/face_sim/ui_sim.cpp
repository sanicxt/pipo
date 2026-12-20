// Renders the boot, sleep, menu and clock screens (ui_screens.cpp) on the host.
//
//   build/face_sim/ui_sim <boot|sleep|menu|clock> out.bin
//   python3 tools/face_sim/render.py out.bin out
//
// Frames are 33 ms apart, like the device main loop.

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
        {14, 37, true, 76, true, true},   // afternoon
        {9, 5, false, 100, false, true},  // 12 h
        {12, 0, true, 54, true, true},    // noon
        {16, 20, true, 9, true, true},    // low battery
        {23, 48, true, 40, false, true},  // no link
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
            v.battery_pct = c.bat;
            v.ble_connected = c.ble;
            ui::draw_clock(d, v);
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s <boot|sleep|menu|clock> <out.bin>\n", argv[0]);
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
    else {
        std::fprintf(stderr, "unknown screen\n");
        return 1;
    }
    std::fclose(out);
    std::printf("%d frames\n", d.frames());
    return 0;
}
