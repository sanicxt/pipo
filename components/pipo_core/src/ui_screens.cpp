#include "pipo/ui_screens.hpp"

#include "pipo/face_looks.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace pipo::ui {

namespace {

float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

// Outline of a rounded box: filled, then hollowed out with the background.
void rframe(DisplayBackend& d, int x, int y, int w, int h, int r, int fg) {
    d.set_color(fg);
    d.fill_rbox(x, y, w, h, r);
    d.set_color(fg ? 0 : 1);
    d.fill_rbox(x + 1, y + 1, w - 2, h - 2, r > 1 ? r - 1 : 0);
    d.set_color(fg);
}

// Too big for the 8 KB main stack, and only the main loop draws.
Canvas s_canvas;
Path s_path;

Canvas& canvas(DisplayBackend& d) {
    s_canvas.bind(d.buffer(), d.width(), d.height());
    return s_canvas;
}

int s_style = 0;

void face(DisplayBackend& d, LittleFace f) {
    f.style = s_style;
    draw_little_face(canvas(d), s_path, f);
}

// A look's symbol, scaled and placed like a little face.
void symbol(DisplayBackend& d, Fx fx, float t, float cx, float cy, float scale, float amount = 1.0f) {
    struct Place {
        float cx, cy, scale;
    } place{cx, cy, scale};
    canvas(d);
    draw_fx(fx, t, amount, s_path, [](void* ctx, Path& path, Fill fill) {
        const Place& at = *static_cast<const Place*>(ctx);
        for (int i = 0; i < path.n; ++i) {
            path.pts[i].x = at.cx + path.pts[i].x * at.scale;
            path.pts[i].y = at.cy + path.pts[i].y * at.scale;
        }
        s_canvas.fill(path, fill);
    }, &place);
}

// A face playing its look's act (without the 3D turn the engine adds).
LittleFace acting(int look, float t, float cx, float cy, float scale) {
    const EyeStyle& st = eye_style(s_style);
    const ActPose p = act_pose(styled_act(face_look(look).act, st), t * st.pace, st.snap);
    LittleFace f;
    f.look = look;
    f.cx = cx + p.x * scale;
    f.cy = cy + p.y * scale;
    f.scale = scale;
    f.sx = 1.0f + p.sx;
    f.sy = 1.0f + p.sy;
    f.open = p.open;
    f.look_x = p.yaw * 0.12f * scale;
    if (p.mouth > 0.5f) f.mouth_open = p.mouth * scale;
    return f;
}

bool blinking(uint32_t now_ms, uint32_t every = 3100) { return now_ms % every < 110; }

void text_centred(DisplayBackend& d, int y, const char* text) {
    d.set_color(1);
    d.draw_text(std::max(0, (d.width() - d.text_width(text)) / 2), y, text);
}

void heart(DisplayBackend& d, float cx, float cy, float scale, Fill fill = Fill::kSolid) {
    Canvas& c = canvas(d);
    if (!c.valid()) return;
    s_path.clear();
    add_heart(s_path, cx, cy, scale);
    c.fill(s_path, fill);
}

// Progress as a trail of crumbs with a little heart hopping along it.
void heart_trail(DisplayBackend& d, float pct, int y, uint32_t now_ms) {
    constexpr int kDots = 12;
    constexpr int kStep = 9;
    const int x0 = (d.width() - (kDots - 1) * kStep) / 2;
    const float at = clampf(pct, 0.0f, 100.0f) * 0.01f * (kDots - 1);
    d.set_color(1);
    for (int i = 0; i < kDots; ++i) {
        const int x = x0 + i * kStep;
        if (static_cast<float>(i) < at - 0.4f) d.fill_circle(x, y, 1);
        else if (static_cast<float>(i) > at + 0.6f) d.draw_pixel(x, y);
    }
    const float hop = std::fabs(std::sin(static_cast<float>(now_ms) * 0.008f)) * 2.0f;
    heart(d, x0 + at * kStep + 0.5f, y - 0.5f - hop, 0.24f);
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

void draw_ble_rune(DisplayBackend& d, int x, int y) {
    d.draw_vline(x + 2, y, 9);
    d.draw_line(x + 2, y, x + 4, y + 2);
    d.draw_line(x + 4, y + 2, x, y + 6);
    d.draw_line(x + 2, y + 8, x + 4, y + 6);
    d.draw_line(x + 4, y + 6, x, y + 2);
}

// Battery outline with up to four segments (no number: the ADC reading is
// too rough for one); returns the width used.
int draw_battery(DisplayBackend& d, int right_x, int y, int bars) {
    bars = std::clamp(bars, 0, 4);
    const int x = right_x - 20;
    rframe(d, x, y, 19, 7, 1, 1);
    d.fill_box(x + 19, y + 2, 2, 3);
    for (int i = 0; i < bars; ++i) d.fill_box(x + 2 + i * 4, y + 2, 3, 3);
    return right_x - x;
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

const char* const kWeekdays[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
const char* const kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                               "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

}  // namespace

void set_eye_style(int index) { s_style = index; }

// ---------------------------------------------------------------------------
// Boot

void BootScreen::set(int progress_pct, const char* status, BootMood mood) {
    target_pct_ = std::clamp(progress_pct, 0, 100);
    if (status == nullptr) status = "";
    if (std::strcmp(status, status_) != 0) {
        std::snprintf(status_, sizeof(status_), "%s", status);
        status_changed_ = true;
    }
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
    }
    if (status_changed_) {
        status_changed_ = false;
        status_since_ms_ = now_ms;
    }
    const uint32_t in_mood = now_ms - mood_since_ms_;
    const float t = static_cast<float>(in_mood) * 0.001f;
    shown_pct_ += (static_cast<float>(target_pct_) - shown_pct_) * clampf(dt * 6.0f, 0.0f, 1.0f);

    constexpr float kCy = 21.0f;
    constexpr float kScale = 0.78f;
    static constexpr int kLooks[] = {LOOK_SLEEPY,  LOOK_SLEEPY, LOOK_SURPRISED, LOOK_FOCUSED,
                                     LOOK_CURIOUS, LOOK_GLEE,   LOOK_WORRIED};
    int look = kLooks[static_cast<int>(mood_)];
    if (mood_ == BootMood::kAwake && in_mood > 900) look = LOOK_NORMAL;
    LittleFace f = acting(look, t, 64.0f, kCy, kScale);
    if (mood_ == BootMood::kSleepy) f = acting(look, t * 0.6f, 64.0f, kCy, kScale);  // no yawn yet

    // Every new mood starts with a snap of the eyelids and a stretch.
    const float land = clampf(t * 6.0f, 0.0f, 1.0f);
    f.open *= land;
    f.sy *= 1.0f + 0.25f * land * (1.0f - land) * 4.0f;

    if (mood_ == BootMood::kYawn) {
        const Key open[] = {{0, 0.0f}, {260, 13.0f}, {540, 15.0f}, {740, 0.0f}};
        const Key lift[] = {{0, 0.0f}, {300, -4.0f}, {560, -4.0f}, {760, 1.0f}};
        f = LittleFace{};
        f.look = LOOK_SLEEPY;
        f.cy = kCy + keyframes(lift, 4, in_mood);
        f.scale = kScale;
        f.mouth_open = keyframes(open, 4, in_mood);
    } else if (mood_ == BootMood::kLookDown) {
        f.look_y = 2.0f + std::sin(t * 5.0f);
    } else if (mood_ == BootMood::kAwake && in_mood > 900) {
        f.look_x = static_cast<float>(static_cast<int>((now_ms / 700) % 3) - 1) * 3.0f;
        if (blinking(now_ms, 1900)) f.open = 0.0f;
    }

    d.clear();
    face(d, f);
    if (mood_ != BootMood::kYawn && mood_ != BootMood::kFocus) {
        symbol(d, mood_ == BootMood::kHappy ? Fx::kHearts : face_look(look).fx, t, 64.0f, kCy + 2.0f, kScale,
               clampf(t * 4.0f, 0.0f, 1.0f));
    }
    d.set_font_small();
    // Typed out in place: centred by its full width, so it doesn't slide.
    const size_t len = std::strlen(status_);
    const size_t shown = std::min<size_t>(len, 1 + (now_ms - status_since_ms_) / 26);
    char typed[sizeof(status_)];
    std::memcpy(typed, status_, shown);
    typed[shown] = '\0';
    const int tx = std::max(0, (d.width() - d.text_width(status_)) / 2);
    d.set_color(1);
    d.draw_text(tx, 50, typed);
    if (shown < len) d.fill_box(tx + static_cast<int>(shown) * 6, 43, 4, 7);  // the cursor
    heart_trail(d, shown_pct_, 59, now_ms);
    d.send_buffer();
}

// ---------------------------------------------------------------------------
// Sleep

float SleepScreen::brightness(uint32_t now_ms) const {
    const uint32_t t = now_ms - start_ms_;
    const Key k[] = {{3500, 1.0f}, {kDurationMs, 0.0f}};
    return keyframes(k, 2, t);
}

bool SleepScreen::frame(DisplayBackend& d, uint32_t now_ms) {
    const uint32_t t = now_ms - start_ms_;
    // Starts closed: the swap from the face engine reads as a slow blink.
    const Key lids[] = {{0, 0.0f},     {260, 0.9f},  {480, 0.8f},   // heavy lids
                        {600, 0.0f},   {1350, 0.0f},                // yawn
                        {1500, 0.7f},  {1750, 0.6f}, {2050, 0.1f},  // nodding off...
                        {2130, 1.3f},  {2330, 1.1f},                // jerks awake
                        {2600, 0.0f}};                              // and gone
    const Key head[] = {{0, 0.0f},     {560, 0.0f},  {820, -5.0f}, {1200, -5.0f}, {1400, 0.0f},
                        {2050, 7.0f},  {2130, -4.0f}, {2300, 0.0f}, {2900, 1.0f}};
    const Key gape[] = {{560, 0.0f}, {800, 17.0f}, {1180, 19.0f}, {1380, 0.0f}};
    const Key cover[] = {{2500, 0.0f}, {3050, 1.0f}};
    const float open = keyframes(lids, 11, t);
    const float up = keyframes(cover, 2, t);

    LittleFace f;
    const bool shut = open < 0.12f;
    f.look = shut ? LOOK_SLEEPY : LOOK_UNIMPRESSED;
    f.cy = 32.0f + keyframes(head, 9, t) - 5.0f * up;
    f.open = shut ? 1.0f : open;
    const float yawn = keyframes(gape, 4, t);
    if (yawn > 0.5f) f.mouth_open = yawn;

    d.clear();
    face(d, f);
    if (up > 0.02f) {
        symbol(d, Fx::kSnooze, static_cast<float>(t - 2500) * 0.001f, f.cx, f.cy, 1.0f, up);
        // Tucked in: a blanket with a soft hem, and the moon comes out.
        const int top = 64 - static_cast<int>(std::lround(up * 19.0f));
        d.set_color(0);
        d.fill_box(0, top - 1, 128, 65 - top);
        d.set_color(1);
        for (int x = 4; x < 128; x += 12) d.fill_circle(x + 2, top + 3, 4);
        Canvas& c = canvas(d);
        if (c.valid()) {
            for (int y = top + 7; y < 64; ++y) c.span(y, 0, 128, Fill::kDither25);
        }
        for (int i = 0; i < 4; ++i) heart(d, 17.0f + i * 31.0f, top + 13.5f, 0.2f);
        const int my = static_cast<int>(std::lround(up * 11.0f));
        d.fill_circle(13, my, 6);
        d.set_color(0);
        d.fill_circle(16, std::max(6, my) - 2, 5);
        d.set_color(1);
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
    const int rise = static_cast<int>(std::lround((1.0f - back) * 52.0f));

    constexpr int kCardW = 59;
    constexpr int kCardH = 46;
    constexpr int kCardY = 3;
    constexpr int kCardX[2] = {3, 66};

    // Contents in white; the highlight is then XOR-ed on top, so whatever it
    // covers flips to black wherever it is mid-slide.
    const float pos = clampf(v.cursor_pos, 0.0f, 1.0f);
    const float t = static_cast<float>(v.now_ms) * 0.001f;
    d.set_font_small();
    for (int i = 0; i < 2; ++i) {
        const bool chosen = (pos > 0.5f) == (i == 1);
        const float cx = kCardX[i] + kCardW * 0.5f;
        const int y = kCardY + rise;
        const char* label;
        d.set_color(1);
        if (y < 64) d.draw_rframe(kCardX[i], y, kCardW, kCardH, 7);
        if (i == 1 && !v.clock_mode) {
            icon_clock(d, static_cast<int>(cx), y + 18, 1);
            label = "clock";
        } else {
            // Only the chosen one is alive; the other holds still.
            const int look = i == 0 ? LOOK_SLEEPY : LOOK_JOY;
            LittleFace f = chosen ? acting(look, t, cx, y + 17.0f, 0.5f) : LittleFace{};
            if (!chosen) {
                f.look = look;
                f.cx = cx;
                f.cy = y + 17.0f;
                f.scale = 0.5f;
            }
            f.cheeks = false;  // dither turns to noise when flipped
            face(d, f);
            if (chosen) symbol(d, face_look(look).fx, t, cx, y + 20.0f, 0.5f);
            label = i == 0 ? "sleep" : "face";
        }
        d.set_color(1);
        d.draw_text(static_cast<int>(cx) - d.text_width(label) / 2, y + 41, label);
    }
    const int hx = kCardX[0] + static_cast<int>(std::lround(pos * static_cast<float>(kCardX[1] - kCardX[0])));
    if (kCardY + rise < 64) {
        d.set_color(2);
        d.fill_rbox(hx + 2, kCardY + 2 + rise, kCardW - 4, kCardH - 4, 5);
    }
    text_centred(d, 61 + rise, "tap next, hold pick");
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
    if (v.battery_bars >= 0) {
        right -= draw_battery(d, right, 2, v.battery_bars) + 4;
    }
    if (v.ble_connected) {
        draw_ble_rune(d, right - 5, 1);
    }

    // Time.
    int hour = v.hour;
    const bool is_pm = hour >= 12;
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
    constexpr int kBaseline = 48;
    constexpr int kGap = 8;
    const bool beat = (v.second & 1) == 0;
    d.set_font_large();
    const int cx = d.width() / 2;
    d.draw_text(cx - kGap - d.text_width(hh), kBaseline, hh);
    d.draw_text(cx + kGap, kBaseline, mm);
    // The colon breathes with the seconds and now and then blinks.
    if (canvas(d).valid()) {
        const bool blink = v.has_time && v.second % 10 == 9;
        const float r = beat ? 3.0f : 2.4f;
        s_path.clear();
        for (const float y : {26.0f, 40.0f}) s_path.ellipse(cx, y, blink ? 3.4f : r, blink ? 1.0f : r);
        s_canvas.fill(s_path, Fill::kSolid);
    }
    d.set_font_small();
    if (!v.use_24h && v.has_time) d.draw_text(d.width() - 13, kBaseline, is_pm ? "pm" : "am");

    // Pipo strolls across once a minute, a hop a second, and naps at night.
    const bool night = v.has_time && (v.hour >= 23 || v.hour < 6);
    LittleFace f;
    f.look = night ? LOOK_SLEEPY : v.battery_bars == 0 ? LOOK_SAD : v.has_time ? LOOK_NORMAL : LOOK_CURIOUS;
    f.scale = 0.24f;
    f.cx = v.has_time ? 12.0f + static_cast<float>(v.second) * (104.0f / 59.0f) : 64.0f;
    f.cy = beat || night ? 58.5f : 56.5f;
    f.mouth = false;
    f.open = v.second % 7 == 6 ? 0.0f : 1.0f;
    d.set_color(1);
    for (int x = 4; x < static_cast<int>(f.cx) - 13; x += 6) d.draw_pixel(x, 61);  // footprints
    face(d, f);
    d.send_buffer();
}

// ---------------------------------------------------------------------------
// Update, practice, confirm

void draw_update(DisplayBackend& d, const UpdateView& v, uint32_t now_ms) {
    const float t = static_cast<float>(now_ms) * 0.001f;
    d.clear();
    d.set_font_small();
    if (v.state == UpdateView::kEating) {
        text_centred(d, 9, "yum, new tricks!");
        // Crumbs stream into a chewing mouth.
        const float chew = std::fabs(std::sin(t * 9.0f));
        LittleFace f;
        f.look = LOOK_HAPPY;
        f.cy = 28.0f + chew;
        f.scale = 0.62f;
        f.mouth_open = 2.0f + 6.0f * chew;
        f.open = blinking(now_ms) ? 0.0f : 1.0f;
        face(d, f);
        d.set_color(1);
        for (int i = 0; i < 4; ++i) {
            const uint32_t p = (now_ms / 14 + static_cast<uint32_t>(i) * 16) % 64;
            const int side = i & 1 ? 1 : -1;
            const int x = 64 + side * static_cast<int>(66 - p);
            const int y = 37 - static_cast<int>(p * (64 - p) / 90);
            if (p < 58) d.fill_box(x, y, 2, 2);
        }
        char line[40];
        std::snprintf(line, sizeof(line), "%d%%  %s", v.percent, v.detail);
        text_centred(d, 52, line);
        heart_trail(d, static_cast<float>(v.percent), 60, now_ms);
    } else {
        const bool ok = v.state == UpdateView::kDone;
        const int look = ok ? LOOK_GLEE : LOOK_SAD;
        face(d, acting(look, t, 64.0f, 22.0f, 0.75f));
        symbol(d, ok ? Fx::kHearts : Fx::kDrop, t, 64.0f, 24.0f, 0.75f);
        text_centred(d, 50, ok ? "ta-da! all done" : "oh no, tummy ache");
        text_centred(d, 61, v.detail);
    }
    d.send_buffer();
}

void draw_practice(DisplayBackend& d, const char* gesture, bool started, float progress, bool done, uint32_t now_ms) {
    const float t = static_cast<float>(now_ms) * 0.001f;
    const int look = done ? LOOK_JOY : started ? LOOK_FOCUSED : LOOK_CURIOUS;
    d.clear();
    d.set_font_small();
    char line[32];
    std::snprintf(line, sizeof(line), done ? "got it!" : started ? "show me: %s!" : "ready to %s?", gesture);
    face(d, acting(look, t, 64.0f, 22.0f, 0.75f));
    text_centred(d, 50, line);
    heart_trail(d, progress * 100.0f, 59, now_ms);
    d.send_buffer();
}

void draw_confirm(DisplayBackend& d, const char* what, float left, uint32_t now_ms) {
    const float t = static_cast<float>(now_ms) * 0.001f;
    // An arrow taps the top of the head, which gives a little each time.
    const float tap = std::fabs(std::sin(t * 4.0f));
    const float squash = tap > 0.8f ? (tap - 0.8f) * 0.8f : 0.0f;
    d.clear();
    LittleFace f;
    f.look = LOOK_CURIOUS;
    f.scale = 0.62f;
    f.cy = 30.0f + squash * 8.0f;
    f.sx = 1.0f + squash;
    f.sy = 1.0f - squash;
    f.look_y = -1.5f;
    f.open = blinking(now_ms) ? 0.0f : 1.0f;
    face(d, f);
    const int ay = static_cast<int>(std::lround(tap * 6.0f));
    d.set_color(1);
    d.fill_box(62, ay, 5, 6);
    d.fill_triangle(58, ay + 6, 70, ay + 6, 64, ay + 12);
    d.set_font_small();
    text_centred(d, 51, "boop my head");
    text_centred(d, 60, what);
    d.fill_box(0, 63, static_cast<int>(128.0f * clampf(left, 0.0f, 1.0f)), 1);
    d.send_buffer();
}

void draw_low_power(DisplayBackend& d) {
    d.clear();
    LittleFace f;
    f.look = LOOK_SLEEPY;
    f.cy = 16.0f;
    f.scale = 0.7f;
    face(d, f);
    d.set_font_small();
    text_centred(d, 46, "so... hungry...");
    text_centred(d, 59, "charge me, then tap");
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

// Pipo hanging over the top edge of the card, reading along.
void peek_over(DisplayBackend& d, int cx, int edge, int look, float shift, uint32_t t) {
    if (edge > 63) return;
    LittleFace f;
    f.look = look;
    f.cx = static_cast<float>(cx);
    f.cy = static_cast<float>(edge) - 7.0f;
    f.scale = 0.31f;
    f.look_x = shift;
    f.open = blinking(t + 1700, 3400) ? 0.0f : 1.0f;
    f.mouth = f.cheeks = false;
    face(d, f);
    // Paws over the edge.
    for (const int x : {cx - 14, cx + 7}) {
        d.set_color(0);
        d.fill_rbox(x - 1, edge - 2, 9, 7, 3);
        d.set_color(1);
        d.fill_rbox(x, edge - 1, 7, 5, 2);
    }
}

// Icon, label and clock across the top, with room for the eyes on the right.
void notice_header(DisplayBackend& d, const NoticeView& v, int right) {
    d.set_color(1);
    d.set_font_small();
    if (v.icon != nullptr) d.draw_xbmp(0, 0, 16, 16, v.icon);
    const int cw = char_w(d);
    // The app's name matters more than the time when both don't fit.
    if (v.clock[0] != '\0' && 26 + d.text_width(v.label) + d.text_width(v.clock) <= right) {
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
    notice_header(d, v, 95);
    peek_over(d, 112, top, t < 700 ? LOOK_SURPRISED : LOOK_NORMAL, look, t);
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

    constexpr int kCy = 31;
    const float secs = static_cast<float>(t) * 0.001f;
    LittleFace f = acting(ended ? LOOK_JOY : buzzing ? LOOK_SURPRISED : LOOK_HAPPY, ended ? secs : 0.0f, 64.0f + shake,
                          kCy, 0.6f);
    if (!ended) f.open = clampf(static_cast<float>(t) / 220.0f, 0.0f, 1.0f);  // eyes pop open on arrival
    face(d, f);
    if (ended) symbol(d, Fx::kNotes, secs, 64.0f, kCy + 4.0f, 0.8f);
    if (buzzing) {
        // Waves spread outward while it buzzes.
        const int reach = static_cast<int>((t / 90) % 3);
        for (int i = 0; i <= reach; ++i) {
            sound_arc(d, 64, kCy, 40 + i * 6, 1);
            sound_arc(d, 64, kCy, 40 + i * 6, -1);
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
