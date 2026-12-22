#include "pipo/ui_screens.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace pipo::ui {

namespace {

enum class EyeShape : uint8_t { kOpen, kDroopy, kClosed, kHappy, kWorriedLeft, kWorriedRight };

float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

// Outline of a rounded box: filled, then hollowed out with the background.
void rframe(DisplayBackend& d, int x, int y, int w, int h, int r, int fg) {
    d.set_color(fg);
    d.fill_rbox(x, y, w, h, r);
    d.set_color(fg ? 0 : 1);
    d.fill_rbox(x + 1, y + 1, w - 2, h - 2, r > 1 ? r - 1 : 0);
    d.set_color(fg);
}

// One eye centred on (cx, cy). `open` squashes it vertically for blinks.
void draw_eye(DisplayBackend& d, int cx, int cy, int w, int h, int r, EyeShape shape, float open = 1.0f) {
    const int x0 = cx - w / 2;
    const int x1 = x0 + w - 1;
    d.set_color(1);
    if (shape == EyeShape::kOpen || shape == EyeShape::kDroopy || shape == EyeShape::kWorriedLeft ||
        shape == EyeShape::kWorriedRight) {
        const int hh = static_cast<int>(static_cast<float>(h) * clampf(open, 0.0f, 1.0f) + 0.5f);
        if (hh <= 3) {
            shape = EyeShape::kClosed;
        } else if (shape == EyeShape::kDroopy) {
            // Heavy lids: a flat lid comes down over the eye, the rounded
            // bottom stays put.
            const int top = cy - h / 2;
            d.fill_rbox(x0, top, w, h, r);
            d.set_color(0);
            d.fill_box(x0 - 1, top - 1, w + 2, h - hh + 1);
            d.set_color(1);
            return;
        } else {
            const int top = cy - hh / 2;
            d.fill_rbox(x0, top, w, hh, std::min(r, hh / 2));
            if (shape != EyeShape::kOpen) {
                // Outer top corner cut away so the lids droop outwards:
                // a small, unsure look rather than an angry one.
                d.set_color(0);
                const int cut_w = w / 2;
                const int cut_h = hh / 3;
                if (shape == EyeShape::kWorriedLeft) {
                    d.fill_triangle(x0 - 1, top - 1, x0 - 1 + cut_w, top - 1, x0 - 1, top + cut_h);
                } else {
                    d.fill_triangle(x1 + 1, top - 1, x1 + 1 - cut_w, top - 1, x1 + 1, top + cut_h);
                }
                d.set_color(1);
            }
            return;
        }
    }
    if (shape == EyeShape::kClosed) {
        // A soft downward curve, like a content sleeping eye.
        const int t = w >= 14 ? 2 : 1;
        for (int i = 0; i < t; ++i) d.draw_hline(x0 + 3, cy + i, w - 6);
        d.draw_hline(x0 + 1, cy - 1, 2);
        d.draw_hline(x1 - 2, cy - 1, 2);
        if (t > 1) {
            d.draw_hline(x0 + 2, cy, 1);
            d.draw_hline(x1 - 2, cy, 1);
            d.draw_pixel(x0, cy - 2);
            d.draw_pixel(x1, cy - 2);
        }
        return;
    }
    // kHappy: an arch (^) made of a rounded box with a smaller one cut out.
    const int hh = std::max(6, h * 3 / 4);
    const int thick = std::max(2, w / 5);
    const int top = cy - hh / 2;
    d.fill_rbox(x0, top, w, hh, std::min(r + 2, hh / 2));
    d.set_color(0);
    d.fill_rbox(x0 + thick, top + thick, w - 2 * thick, hh + 4, std::max(1, std::min(r + 2, hh / 2) - thick));
    d.set_color(1);
}

void draw_pair(DisplayBackend& d, int cx, int cy, int w, int h, int gap, int r, EyeShape shape,
               float open = 1.0f) {
    const int off = (gap + w) / 2;
    EyeShape left = shape;
    EyeShape right = shape;
    if (shape == EyeShape::kWorriedLeft) right = EyeShape::kWorriedRight;
    draw_eye(d, cx - off, cy, w, h, r, left, open);
    draw_eye(d, cx + off, cy, w, h, r, right, open);
}

// 3x3 "z" drawn with lines so it is smaller than the smallest font.
void tiny_z(DisplayBackend& d, int x, int y, int s) {
    if (x < 0 || y < 0 || x + s > 128 || y + s > 64) return;  // u8g2 lines wrap off-screen
    d.draw_hline(x, y, s);
    d.draw_line(x + s - 1, y, x, y + s - 1);
    d.draw_hline(x, y + s - 1, s);
}

// 7x6 heart.
const uint8_t kHeart[] = {0x36, 0x7F, 0x7F, 0x3E, 0x1C, 0x08};

void draw_heart(DisplayBackend& d, int x, int y) { d.draw_xbmp(x, y, 7, 6, kHeart); }

// Anime-style blush: three short slashes.
void draw_blush(DisplayBackend& d, int cx, int y) {
    for (int i = 0; i < 3; ++i) d.draw_line(cx - 4 + i * 3, y + 2, cx - 3 + i * 3, y);
}

// z's drifting up and to the right from (x, y), growing as they rise.
void float_zs(DisplayBackend& d, int x, int y, uint32_t t) {
    for (int i = 0; i < 3; ++i) {
        const int p = static_cast<int>((t / 40 + static_cast<uint32_t>(i) * 30) % 90);
        tiny_z(d, x + p / 4, y - p / 3, 3 + p / 30);
    }
}

// Small round "o" mouth (yawn), r = 0 draws nothing.
void draw_mouth_o(DisplayBackend& d, int cx, int cy, int r) {
    if (r <= 0) return;
    d.set_color(1);
    d.fill_rbox(cx - r, cy - r - r / 3, 2 * r, 2 * r + 2 * (r / 3), r);
    if (r >= 3) {
        d.set_color(0);
        d.fill_rbox(cx - r + 2, cy - r - r / 3 + 2, 2 * r - 4, 2 * r + 2 * (r / 3) - 4, r - 2);
        d.set_color(1);
    }
}

float ease_in_out(float t) {
    t = clampf(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Piecewise animation helper: value at time t between keyframes.
struct Key {
    uint32_t t;
    float v;
};
float keyframes(const Key* k, int n, uint32_t t) {
    if (t <= k[0].t) return k[0].v;
    for (int i = 1; i < n; ++i) {
        if (t <= k[i].t) {
            const float u = static_cast<float>(t - k[i - 1].t) / static_cast<float>(k[i].t - k[i - 1].t);
            return k[i - 1].v + (k[i].v - k[i - 1].v) * ease_in_out(u);
        }
    }
    return k[n - 1].v;
}

// A little mitten raised to cover a yawn. `t` is ms since the mouth started
// opening; the hand rises at `up`, pats while the mouth is wide and drops
// away by `down_end`.
void draw_yawn_hand(DisplayBackend& d, int mouth_cx, int mouth_cy, uint32_t t, uint32_t up_start,
                    uint32_t up_end, uint32_t down_start, uint32_t down_end) {
    const Key k[] = {{up_start, 1.0f}, {up_end, 0.0f}, {down_start, 0.0f}, {down_end, 1.0f}};
    const float away = keyframes(k, 4, t);
    if (t < up_start || away >= 0.99f) return;
    int y = mouth_cy - 3 + static_cast<int>(std::lround(away * 24.0f));
    if (t > up_end && t < down_start) y += static_cast<int>((t / 90) % 2);  // pat pat
    const int x = mouth_cx - 4;
    // Black margin so the hand reads in front of the mouth.
    d.set_color(0);
    d.fill_rbox(x - 4, y - 1, 21, 16, 5);
    d.set_color(1);
    d.fill_rbox(x, y, 15, 14, 5);
    d.fill_rbox(x - 3, y + 7, 6, 5, 2);  // thumb, towards the mouth
    d.set_color(0);
    d.draw_vline(x + 4, y, 5);  // fingers
    d.draw_vline(x + 7, y, 5);
    d.draw_vline(x + 10, y, 5);
    d.set_color(1);
}

void draw_ble_rune(DisplayBackend& d, int x, int y) {
    d.draw_vline(x + 2, y, 9);
    d.draw_line(x + 2, y, x + 4, y + 2);
    d.draw_line(x + 4, y + 2, x, y + 6);
    d.draw_line(x + 2, y + 8, x + 4, y + 6);
    d.draw_line(x + 4, y + 6, x, y + 2);
}

// Battery outline with a fill bar; returns the width used.
int draw_battery(DisplayBackend& d, int right_x, int y, int pct) {
    pct = std::clamp(pct, 0, 100);
    char buf[8];
    std::snprintf(buf, sizeof(buf), "%d%%", pct);
    const int tw = d.text_width(buf);
    const int x = right_x - tw - 16;
    rframe(d, x, y, 12, 7, 1, 1);
    d.fill_box(x + 12, y + 2, 2, 3);
    const int fill = (pct * 8 + 50) / 100;
    if (fill > 0) d.fill_box(x + 2, y + 2, fill, 3);
    d.draw_text(right_x - tw, y + 7, buf);
    return right_x - x;
}

// --- menu icons, drawn in colour c on background !c, centred on (cx, cy) ---

void icon_moon(DisplayBackend& d, int cx, int cy, int c) {
    d.set_color(c);
    d.fill_circle(cx - 1, cy + 1, 7);
    d.set_color(!c);
    d.fill_circle(cx + 3, cy - 2, 6);
    d.set_color(c);
    tiny_z(d, cx + 4, cy - 7, 3);
    tiny_z(d, cx + 7, cy - 11, 3);
}

void icon_clock(DisplayBackend& d, int cx, int cy, int c) {
    d.set_color(c);
    d.fill_circle(cx, cy, 8);
    d.set_color(!c);
    d.fill_circle(cx, cy, 6);
    d.set_color(c);
    d.fill_box(cx, cy - 4, 1, 5);
    d.fill_box(cx, cy, 4, 1);
    d.draw_pixel(cx, cy - 7);
}

void icon_face(DisplayBackend& d, int cx, int cy, int c) {
    d.set_color(c);
    d.fill_rbox(cx - 9, cy - 7, 19, 15, 5);
    d.set_color(!c);
    d.fill_rbox(cx - 5, cy - 3, 4, 6, 1);
    d.fill_rbox(cx + 2, cy - 3, 4, 6, 1);
    d.set_color(c);
}

const char* const kWeekdays[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
const char* const kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                               "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

}  // namespace

// ---------------------------------------------------------------------------
// Boot

void BootScreen::set(int progress_pct, const char* status, BootMood mood) {
    target_pct_ = std::clamp(progress_pct, 0, 100);
    status_ = status != nullptr ? status : "";
    if (mood != mood_) {
        mood_ = mood;
        mood_changed_ = true;
    }
}

void BootScreen::frame(DisplayBackend& d, uint32_t now_ms) {
    if (!started_) {
        started_ = true;
        last_ms_ = now_ms;
        mood_since_ms_ = now_ms;
    }
    const float dt = clampf(static_cast<float>(now_ms - last_ms_) * 0.001f, 0.0f, 0.1f);
    last_ms_ = now_ms;
    if (mood_changed_) {
        mood_changed_ = false;
        mood_since_ms_ = now_ms;
        hop_v_ = -55.0f;  // a little hop on every change, like it noticed something
    }
    const uint32_t in_mood = now_ms - mood_since_ms_;
    const float t = static_cast<float>(now_ms) * 0.001f;

    // Targets per mood.
    float open_target = 1.0f;
    float lx = 0.0f;
    float ly = 0.0f;
    switch (mood_) {
        case BootMood::kSleepy: open_target = 0.0f; break;
        case BootMood::kYawn: open_target = 0.0f; ly = -3.0f; break;
        case BootMood::kAwake: lx = static_cast<float>(static_cast<int>((now_ms / 1500) % 3) - 1) * 4.0f; break;
        case BootMood::kFocus: open_target = 0.7f; lx = std::sin(t * 2.6f) * 6.0f; break;
        case BootMood::kLookDown: open_target = 0.8f; ly = 4.0f; break;
        case BootMood::kHappy: break;
        case BootMood::kWorried: open_target = 0.85f; ly = 1.0f; break;
    }

    // Springs: eyes open with a slight lag, gaze eases, hop settles.
    open_ += (open_target - open_) * clampf(dt * 7.0f, 0.0f, 1.0f);
    look_x_ += (lx - look_x_) * clampf(dt * 9.0f, 0.0f, 1.0f);
    look_y_ += (ly - look_y_) * clampf(dt * 9.0f, 0.0f, 1.0f);
    hop_v_ += (-320.0f * hop_ - 16.0f * hop_v_) * dt;
    hop_ += hop_v_ * dt;
    shown_pct_ += (static_cast<float>(target_pct_) - shown_pct_) * clampf(dt * 6.0f, 0.0f, 1.0f);

    // Blinks: a double blink right after waking, then every few seconds.
    float blink = 1.0f;
    const bool can_blink = mood_ != BootMood::kSleepy && mood_ != BootMood::kHappy && mood_ != BootMood::kYawn;
    if (can_blink) {
        const uint32_t p = now_ms % 2700;
        if (p < 130) blink = 0.1f;
        if (in_mood > 280 && in_mood < 400) blink = 0.1f;
    }

    const float breathe = std::sin(t * 2.2f) * 0.8f;
    const int cx = 64 + static_cast<int>(std::lround(look_x_));
    const int cy = 25 + static_cast<int>(std::lround(look_y_ + hop_ + breathe));

    d.clear();
    d.set_color(1);
    EyeShape shape = EyeShape::kOpen;
    if (mood_ == BootMood::kHappy) shape = EyeShape::kHappy;
    else if (mood_ == BootMood::kWorried) shape = EyeShape::kWorriedLeft;
    else if (open_ < 0.15f) shape = EyeShape::kClosed;
    draw_pair(d, cx, cy, 24, 24, 12, 7, shape, open_ * blink);

    if (mood_ == BootMood::kYawn) {
        // The mouth opens wide, holds, and closes again.
        const Key k[] = {{0, 0.0f}, {250, 6.0f}, {520, 7.0f}, {720, 0.0f}};
        draw_mouth_o(d, cx, cy + 20, static_cast<int>(keyframes(k, 4, in_mood) + 0.5f));
        draw_yawn_hand(d, cx, cy + 20, in_mood, 120, 300, 560, 760);
    }
    if (mood_ == BootMood::kHappy) {
        // Blush on the outer cheeks, hearts floating up above them.
        draw_blush(d, cx - 36, cy + 3);
        draw_blush(d, cx + 36, cy + 3);
        for (int i = 0; i < 2; ++i) {
            const uint32_t ph = (in_mood + static_cast<uint32_t>(i) * 600) % 1200;
            const int hx = i == 0 ? cx - 44 : cx + 37;
            draw_heart(d, hx, cy - 6 - static_cast<int>(ph / 80));
        }
    }
    if (mood_ == BootMood::kSleepy) {
        float_zs(d, 98, 22, now_ms);
    }

    d.set_font_small();
    if (mood_ != BootMood::kYawn) {
        const int tw = d.text_width(status_);
        d.draw_text((d.width() - tw) / 2, 51, status_);
    }

    // Progress pill.
    const int px = 34;
    const int pw = 60;
    rframe(d, px, 56, pw, 7, 3, 1);
    const int fill = static_cast<int>(static_cast<float>(pw - 4) * clampf(shown_pct_, 0.0f, 100.0f) / 100.0f);
    if (fill > 0) d.fill_rbox(px + 2, 58, std::max(fill, 3), 3, 1);
    d.send_buffer();
}

// ---------------------------------------------------------------------------
// Sleep

void SleepScreen::begin(int eye_w, int eye_h, int gap, int radius, uint32_t now_ms) {
    // Keep the eyes inside the panel even with odd user sizes.
    w_ = std::clamp(eye_w, 12, 50);
    h_ = std::clamp(eye_h, 12, 40);
    gap_ = std::clamp(gap, 4, 30);
    r_ = std::clamp(radius, 2, 14);
    start_ms_ = now_ms;
}

float SleepScreen::brightness(uint32_t now_ms) const {
    const uint32_t t = now_ms - start_ms_;
    const Key k[] = {{2900, 1.0f}, {kDurationMs, 0.0f}};
    return keyframes(k, 2, t);
}

bool SleepScreen::frame(DisplayBackend& d, uint32_t now_ms) {
    const uint32_t t = now_ms - start_ms_;
    // Lid opening (1 = open). Starts closed: the swap from the face engine
    // reads as a slow blink into heavy lids.
    const Key lids[] = {{0, 0.1f},    {260, 0.6f},  {420, 0.6f},  // heavy lids
                        {560, 0.0f},  {1150, 0.0f},               // yawn, eyes squeezed
                        {1350, 0.4f}, {1650, 0.3f},               // groggy
                        {1900, 0.12f},                            // nodding off...
                        {1980, 0.55f}, {2150, 0.5f},              // jerks awake
                        {2550, 0.0f}};                            // and gone
    // Head height offset (+ = down).
    const Key head[] = {{0, 0.0f},     {560, 0.0f}, {800, -3.0f}, {1150, -3.0f},  // stretch on the yawn
                        {1350, 0.0f},  {1900, 5.0f},                              // slow nod
                        {1980, -1.0f}, {2150, 0.0f}, {2700, 3.0f}};               // settle down
    const Key mouth[] = {{560, 0.0f}, {760, 6.0f}, {1000, 7.0f}, {1180, 0.0f}};
    const float open = keyframes(lids, 11, t);
    const int dy = static_cast<int>(std::lround(keyframes(head, 9, t)));
    const int cx = 64;
    const int cy = 29 + dy;

    d.clear();
    d.set_color(1);
    const bool yawning = t >= 560 && t < 1150;
    if (yawning || open < 0.08f) {
        draw_pair(d, cx, cy + h_ / 4, w_, h_, gap_, r_, EyeShape::kClosed);
    } else {
        draw_pair(d, cx, cy, w_, h_, gap_, r_, EyeShape::kDroopy, open);
    }
    draw_mouth_o(d, cx, cy + h_ / 2 + 9, static_cast<int>(keyframes(mouth, 4, t) + 0.5f));
    draw_yawn_hand(d, cx, cy + h_ / 2 + 9, t, 680, 860, 1040, 1230);

    if (t > 2500) {
        float_zs(d, cx + (gap_ + w_) / 2 + w_ / 2, cy, t - 2500);
    }
    d.send_buffer();
    return t < kDurationMs;
}

// ---------------------------------------------------------------------------
// Menu

void draw_menu(DisplayBackend& d, const MenuView& v) {
    // Cards rise into place with a small overshoot when the menu opens.
    const float k = clampf(static_cast<float>(v.open_elapsed_ms) / 260.0f, 0.0f, 1.0f);
    const float back = 1.0f + 2.2f * (k - 1.0f) * (k - 1.0f) * (k - 1.0f) + 1.2f * (k - 1.0f) * (k - 1.0f);
    const int rise = static_cast<int>(std::lround((1.0f - back) * 44.0f));

    constexpr int kCardW = 52;
    constexpr int kCardH = 36;
    constexpr int kCardY = 16;
    constexpr int kCardX[2] = {8, 68};

    d.set_font_small();
    d.set_color(1);

    // Peeking eyes follow the highlight and blink now and then.
    const float look = (v.cursor_pos - 0.5f) * 8.0f;
    const bool blink = (v.now_ms % 3200) < 120;
    draw_pair(d, 64 + static_cast<int>(std::lround(look)), 7, 9, 10, 6, 3, EyeShape::kOpen, blink ? 0.1f : 1.0f);

    // Card contents in white; the highlight pill is then XOR-ed on top, so
    // whatever it covers flips to black wherever it is mid-slide.
    const float pos = clampf(v.cursor_pos, 0.0f, 1.0f);
    for (int i = 0; i < 2; ++i) {
        const float near = 1.0f - clampf(std::fabs(pos - static_cast<float>(i)), 0.0f, 1.0f);
        const int y = kCardY - static_cast<int>(std::lround(near * 2.0f)) + rise;
        const int cx = kCardX[i] + kCardW / 2;
        const char* label;
        if (i == 0) {
            icon_moon(d, cx, y + 13, 1);
            label = "sleep";
        } else if (v.clock_mode) {
            icon_face(d, cx, y + 13, 1);
            label = "face";
        } else {
            icon_clock(d, cx, y + 13, 1);
            label = "clock";
        }
        d.set_color(1);
        d.draw_text(cx - d.text_width(label) / 2, y + 32, label);
    }
    const int hx = kCardX[0] + static_cast<int>(std::lround(pos * static_cast<float>(kCardX[1] - kCardX[0])));
    const int hy = kCardY - 2 + static_cast<int>(std::lround(std::fabs(pos - std::round(pos)) * 4.0f)) + rise;
    d.set_color(2);
    d.fill_rbox(hx, hy, kCardW, kCardH, 6);

    d.set_color(1);
    const char* hint = "tap: next  hold: pick";
    d.draw_text((d.width() - d.text_width(hint)) / 2, 63 + rise, hint);
}

// ---------------------------------------------------------------------------
// Clock

void draw_clock(DisplayBackend& d, const ClockView& v) {
    d.clear();
    d.set_color(1);
    d.set_font_small();

    // Top row: date on the left, link and battery on the right.
    char date[20];
    if (v.has_time) {
        std::snprintf(date, sizeof(date), "%s %s %d", kWeekdays[v.weekday % 7], kMonths[v.month % 12], v.mday);
    } else {
        std::snprintf(date, sizeof(date), "set time in app");
    }
    d.draw_text(2, 9, date);
    int right = d.width() - 1;
    if (v.battery_pct >= 0) {
        right -= draw_battery(d, right, 2, v.battery_pct) + 4;
    }
    if (v.ble_connected) {
        draw_ble_rune(d, right - 5, 1);
    }

    // Time.
    int hour = v.hour;
    bool is_pm = hour >= 12;
    if (!v.use_24h) {
        hour %= 12;
        if (hour == 0) hour = 12;
    }
    char hh[4];
    char mm[4];
    if (v.has_time) {
        std::snprintf(hh, sizeof(hh), "%02d", hour);
        std::snprintf(mm, sizeof(mm), "%02d", v.minute);
    } else {
        std::snprintf(hh, sizeof(hh), "--");
        std::snprintf(mm, sizeof(mm), "--");
    }
    constexpr int kBaseline = 55;
    constexpr int kGap = 7;
    d.set_font_large();
    const int cx = d.width() / 2;
    d.draw_text(cx - kGap - d.text_width(hh), kBaseline, hh);
    d.draw_text(cx + kGap, kBaseline, mm);
    if (v.colon_on || !v.has_time) {
        d.fill_circle(cx, 32, 2);
        d.fill_circle(cx, 45, 2);
    }
    d.set_font_small();
    if (!v.use_24h && v.has_time) {
        d.draw_text(d.width() - 13, 63, is_pm ? "pm" : "am");
    }

    d.send_buffer();
}

// ---------------------------------------------------------------------------
// Notifications
//
// All coordinates stay non-negative: u8g2 takes unsigned ones, so anything
// left of or above the panel would wrap around. Cards rise from below.

namespace {

constexpr int kCardY = 17;
constexpr int kCardH = 47;

// Back-out ease used by the menu: 0 -> 1 with a small overshoot.
float back_out(uint32_t elapsed_ms, uint32_t ms) {
    const float k = clampf(static_cast<float>(elapsed_ms) / static_cast<float>(ms), 0.0f, 1.0f);
    return 1.0f + 2.2f * (k - 1.0f) * (k - 1.0f) * (k - 1.0f) + 1.2f * (k - 1.0f) * (k - 1.0f);
}

// Advance of one character. The fonts are monospace; the width of a single
// glyph would leave out the spacing after it.
int char_w(DisplayBackend& d) { return std::max(1, d.text_width("00") - d.text_width("0")); }

// Copies at most `cols` characters of `src` into `out`, ending in ".." when
// it had to cut. The fonts are monospace, so columns are exact.
void fit(const char* src, int cols, char* out, size_t out_size) {
    const size_t len = std::strlen(src);
    size_t n = std::min(len, static_cast<size_t>(std::max(cols, 0)));
    n = std::min(n, out_size - 1);
    std::memcpy(out, src, n);
    out[n] = '\0';
    if (n < len && n >= 2) {
        out[n - 1] = '.';
        out[n - 2] = '.';
    }
}

// A `cols` wide window onto `src` that scrolls one character at a time with
// a pause at the start, for names too long to fit.
void marquee(const char* src, int cols, uint32_t t, char* out, size_t out_size) {
    const int len = static_cast<int>(std::strlen(src));
    if (len <= cols) {
        fit(src, cols, out, out_size);
        return;
    }
    constexpr int kGap = 4;
    constexpr uint32_t kStepMs = 220;
    constexpr uint32_t kPauseMs = 1200;
    const int period = len + kGap;
    const uint32_t cycle = kPauseMs + static_cast<uint32_t>(period) * kStepMs;
    const uint32_t c = t % cycle;
    const int start = c < kPauseMs ? 0 : static_cast<int>((c - kPauseMs) / kStepMs);
    int n = 0;
    for (; n < cols && static_cast<size_t>(n) < out_size - 1; ++n) {
        const int i = (start + n) % period;
        out[n] = i < len ? src[i] : ' ';
    }
    out[n] = '\0';
}

// Word wrap into lines of at most `cols` characters; returns the count.
int wrap(const char* text, int cols, uint8_t* starts, uint8_t* lens, int max_lines) {
    int n = 0;
    int i = 0;
    const int len = static_cast<int>(std::min<size_t>(std::strlen(text), 255));
    while (i < len && n < max_lines) {
        while (i < len && text[i] == ' ') ++i;
        if (i >= len) break;
        int take = len - i;
        if (take > cols) {
            take = cols;
            for (int j = cols; j > 0; --j) {
                if (text[i + j] == ' ') {
                    take = j;
                    break;
                }
            }
        }
        starts[n] = static_cast<uint8_t>(i);
        lens[n] = static_cast<uint8_t>(take);
        ++n;
        i += take;
    }
    return n;
}

// Pipo peeking from the header's corner. `look` shifts the eyes sideways.
void peek_eyes(DisplayBackend& d, int cx, float look, uint32_t t) {
    const bool blink = ((t + 1700) % 3400) < 110;
    draw_pair(d, cx + static_cast<int>(std::lround(look)), 7, 7, 9, 3, 3, EyeShape::kOpen, blink ? 0.1f : 1.0f);
}

// Icon, label and clock across the top, with room for the eyes on the right.
void notice_header(DisplayBackend& d, const NoticeView& v, int right) {
    d.set_color(1);
    d.set_font_small();
    if (v.icon != nullptr) d.draw_xbmp(0, 0, 16, 16, v.icon);
    const int cw = char_w(d);
    if (v.clock[0] != '\0') {
        right -= d.text_width(v.clock);
        d.draw_text(right, 11, v.clock);
        right -= 6;
    }
    char label[24];
    fit(v.label, (right - 20) / cw, label, sizeof(label));
    d.draw_text(20, 11, label);
}

void draw_card_notice(DisplayBackend& d, const NoticeView& v) {
    const uint32_t t = v.elapsed_ms;
    const int top = kCardY + static_cast<int>(std::lround((1.0f - back_out(t, 340)) * 48.0f));
    const int bottom = top + kCardH - 1;  // border row

    d.set_font_small();
    const int cols = (128 - 12) / char_w(d);
    const bool has_sender = v.sender[0] != '\0';
    const int line_h = has_sender ? 9 : 10;
    const int first = top + (has_sender ? 24 : 12);  // first baseline
    const int visible = has_sender ? 3 : 4;

    uint8_t starts[16];
    uint8_t lens[16];
    const int lines = wrap(v.text, cols, starts, lens, 16);

    // Long text moves up a line at a time: it rests on each line and slides
    // briefly in between (a constant crawl is hard to read on a 1-bit panel),
    // finishing a second before the notice times out.
    float scroll = 0.0f;
    if (lines > visible) {
        const int extra = lines - visible;
        constexpr float kHoldMs = 1600.0f;
        const float end = v.duration_ms > 2600 ? static_cast<float>(v.duration_ms) - 1000.0f
                                               : kHoldMs + static_cast<float>(extra) * 1300.0f;
        const float k = clampf((static_cast<float>(t) - kHoldMs) / (end - kHoldMs), 0.0f, 1.0f) *
                        static_cast<float>(extra);
        const float whole = std::floor(k);
        const float slide = clampf((k - whole - 0.75f) / 0.25f, 0.0f, 1.0f);
        const float eased = slide * slide * (3.0f - 2.0f * slide);
        scroll = std::min(static_cast<float>(extra), whole + eased) * static_cast<float>(line_h);
    }
    d.set_color(1);
    char buf[40];
    for (int i = 0; i < lines; ++i) {
        const int y = first + i * line_h - static_cast<int>(std::lround(scroll));
        if (y < first - line_h || y > bottom + 8 || y > 127) continue;
        const int n = std::min<int>(lens[i], sizeof(buf) - 1);
        std::memcpy(buf, v.text + starts[i], n);
        buf[n] = '\0';
        d.draw_text(6, y, buf);
    }
    // Clip the scrolled lines to the card: blank above the text and below
    // the card, then draw the chrome over it.
    d.set_color(0);
    const int clip_top = first - 7;  // cap height of the small font
    if (clip_top > 0) d.fill_box(0, 0, 128, std::min(clip_top, 64));
    // Below the last visible line (its descenders included).
    const int clip_bottom = std::min(bottom, first + (visible - 1) * line_h + 3);
    if (clip_bottom < 64) d.fill_box(0, clip_bottom, 128, 64 - clip_bottom);

    d.set_color(1);
    if (top < 64) d.draw_rframe(0, top, 128, kCardH, 6);  // u8g2 clips what is below the panel
    // The bottom edge drains right to left as the notice runs out.
    if (v.duration_ms > 0 && bottom < 64) {
        const float left = 1.0f - clampf(static_cast<float>(t) / static_cast<float>(v.duration_ms), 0.0f, 1.0f);
        const int keep = static_cast<int>(std::lround(left * 116.0f));
        d.set_color(0);
        d.draw_hline(6 + keep, bottom, 116 - keep);
        d.set_color(1);
    }
    if (has_sender && top + 14 < 64) {
        d.set_font_medium();
        marquee(v.sender, (128 - 12) / char_w(d), t, buf, sizeof(buf));
        d.draw_text(6, top + 13, buf);
        d.set_font_small();
    }

    // Reading along: a slow sweep left to right, then back to the start.
    const float phase = static_cast<float>(t % 2600) / 2600.0f;
    const float look = phase < 0.8f ? -2.0f + 4.0f * phase / 0.8f : 2.0f - 4.0f * (phase - 0.8f) / 0.2f;
    notice_header(d, v, 104);
    peek_eyes(d, 117, v.kind == NoticeKind::kEvent ? 0.0f : look, t);
}

// A ")" of the ring, `r` px from the eyes, squashed to fit between the
// header and the name.
void sound_arc(DisplayBackend& d, int cx, int cy, int r, int side) {
    static const float kArc[5][2] = {{0.766f, -0.643f}, {0.940f, -0.342f}, {1.0f, 0.0f}, {0.940f, 0.342f}, {0.766f, 0.643f}};
    int px = 0;
    int py = 0;
    for (int i = 0; i < 5; ++i) {
        const int x = cx + side * static_cast<int>(std::lround(static_cast<float>(r) * kArc[i][0]));
        const int y = cy + static_cast<int>(std::lround(static_cast<float>(r) * kArc[i][1] * 0.55f));
        if (x < 0 || x > 127 || y < 0 || y > 63) return;
        if (i > 0) d.draw_line(px, py, x, y);
        px = x;
        py = y;
    }
}

void draw_call(DisplayBackend& d, const NoticeView& v) {
    const uint32_t t = v.elapsed_ms;
    const bool ended = v.kind == NoticeKind::kCallEnded;

    // Ring-ring ... ring-ring: two buzzes, then a pause.
    const uint32_t cycle = t % 2000;
    const bool buzzing = !ended && (cycle < 380 || (cycle >= 520 && cycle < 900));
    const int shake = buzzing ? ((t / 33) % 2 == 0 ? 2 : -2) : 0;

    const int cx = 64 + shake;
    const int cy = 33;
    d.set_color(1);
    if (ended) {
        draw_pair(d, cx, cy, 18, 20, 12, 6, EyeShape::kHappy);
    } else {
        // Eyes pop open on arrival, then blink between rings.
        const float open = clampf(static_cast<float>(t) / 220.0f, 0.1f, 1.0f);
        const bool blink = !buzzing && (cycle >= 1500 && cycle < 1610);
        draw_pair(d, cx, cy, 18, 20, 12, 6, EyeShape::kOpen, blink ? 0.1f : open);
        if (buzzing) {
            // Waves spread outward while it buzzes.
            const int reach = static_cast<int>((t / 90) % 3);
            for (int i = 0; i <= reach; ++i) {
                sound_arc(d, 64, cy, 32 + i * 6, 1);
                sound_arc(d, 64, cy, 32 + i * 6, -1);
            }
        }
    }

    char buf[40];
    const char* name = v.sender[0] != '\0' ? v.sender : "unknown";
    d.set_font_medium();
    int cw = char_w(d);
    if (static_cast<int>(std::strlen(name)) * cw > 124) {
        d.set_font_small();
        cw = char_w(d);
    }
    marquee(name, 124 / cw, t, buf, sizeof(buf));
    d.draw_text((128 - d.text_width(buf)) / 2, 62, buf);

    // Header: "calling" with dots, or the goodbye.
    NoticeView head = v;
    char label[24];
    if (ended) {
        head.label = "call ended";
    } else {
        const int dots = static_cast<int>((t / 350) % 4);
        std::snprintf(label, sizeof(label), "%s%.*s", v.label, dots, "...");
        head.label = label;
    }
    notice_header(d, head, 127);
}

}  // namespace

void draw_notice(DisplayBackend& d, const NoticeView& v) {
    switch (v.kind) {
        case NoticeKind::kCall:
        case NoticeKind::kCallEnded:
            draw_call(d, v);
            break;
        case NoticeKind::kMessage:
        case NoticeKind::kEvent:
            draw_card_notice(d, v);
            break;
    }
}


}  // namespace pipo::ui
