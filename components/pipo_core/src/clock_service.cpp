#include "pipo/clock_service.hpp"
#include "pipo/ui_screens.hpp"

#include <cstdio>
#include <ctime>
#include <sys/time.h>
#include <cstdlib>

#include "esp_attr.h"
#include "esp_log.h"

namespace pipo {

namespace {

static const char* kTag = "pipo_clk";

struct RetainedClockState {
    uint32_t magic = 0;
    bool enabled = false;
    bool has_time = false;
    bool has_epoch = false;
    bool use_24_hour = true;
    int16_t tz_offset_minutes = 0;
};

constexpr uint32_t kClockStateMagic = 0x4C434B32U;
constexpr uint32_t kSaneTimeMinSec = 1704067200U; // 2024-01-01
constexpr uint32_t kManualTimeMinSec = 86400U;

RTC_NOINIT_ATTR RetainedClockState s_clock_state;

// Redraw key layout: bits 0-10 minute of day, 12-18 battery bars + 1,
// 30 BLE link, 31 colon phase.
constexpr uint32_t kDrawKeyColonBit = 0x80000000U;
constexpr uint32_t kDrawKeyBleBit = 0x40000000U;

uint64_t read_system_time_ms() {
    struct timeval tv {};
    gettimeofday(&tv, nullptr);
    return static_cast<uint64_t>(tv.tv_sec) * 1000ULL +
           static_cast<uint64_t>(tv.tv_usec / 1000);
}

void set_system_time(uint64_t epoch_ms_value) {
    struct timeval tv {};
    tv.tv_sec = static_cast<time_t>(epoch_ms_value / 1000ULL);
    tv.tv_usec = static_cast<suseconds_t>((epoch_ms_value % 1000ULL) * 1000ULL);
    settimeofday(&tv, nullptr);
}

}  // namespace

uint32_t ClockService::make_draw_key(uint32_t minute_of_day, bool colon_on, bool ble_connected,
                                     int battery_bars) const {
    uint32_t key = minute_of_day | (static_cast<uint32_t>(battery_bars + 1) << 12);
    if (colon_on) {
        key |= kDrawKeyColonBit;
    }
    if (ble_connected) {
        key |= kDrawKeyBleBit;
    }
    return key;
}

void ClockService::save_retained_state() {
    s_clock_state = {kClockStateMagic, enabled_, has_time_, has_epoch_,
                     use_24_hour_, tz_offset_minutes_};
}

void ClockService::update_tz_env() const {
    char tz_buf[32];
    // The sign is written apart so offsets under an hour keep it.
    const int total = std::abs(static_cast<int>(tz_offset_minutes_));
    std::snprintf(tz_buf, sizeof(tz_buf), "GMT%s%d:%02d", tz_offset_minutes_ < 0 ? "-" : "", total / 60, total % 60);
    setenv("TZ", tz_buf, 1);
    tzset();
    ESP_LOGD(kTag, "TZ set to %s", tz_buf);
}

void ClockService::restore(bool enabled, bool use24, int16_t tz_offset, uint64_t epoch_ms_value, uint32_t manual_sec) {
    time_t now = time(nullptr);
    const bool is_sane = now > kSaneTimeMinSec;
    // A time set by hand runs from the first days of 1970 (set_time_of_day);
    // a clock that lost power restarts below that.
    const bool still_running = s_clock_state.has_epoch ? is_sane : now >= kManualTimeMinSec;

    if (s_clock_state.magic == kClockStateMagic && s_clock_state.has_time && still_running) {
        // Deep sleep or soft reset — ESP-IDF maintains gettimeofday() via RTC.
        // Just restore our preference flags.
        enabled_ = s_clock_state.enabled;
        use_24_hour_ = s_clock_state.use_24_hour;
        has_time_ = s_clock_state.has_time;
        has_epoch_ = s_clock_state.has_epoch;
        tz_offset_minutes_ = s_clock_state.tz_offset_minutes;
    } else {
        // Cold boot — restore preferences from NVS.
        enabled_ = enabled;
        use_24_hour_ = use24;
        tz_offset_minutes_ = tz_offset;

        if (epoch_ms_value != 0) {
            has_time_ = true;
            has_epoch_ = true;
            set_system_time(epoch_ms_value);
        } else if (manual_sec != 0) {
            set_time_of_day(manual_sec / 3600, (manual_sec % 3600) / 60, manual_sec % 60);
        } else {
            has_time_ = is_sane;
            has_epoch_ = is_sane;
        }
    }
    update_tz_env();
    save_retained_state();
    last_draw_key_ = UINT32_MAX;
}

void ClockService::set_enabled(bool enabled) {
    enabled_ = enabled;
    save_retained_state();
    last_draw_key_ = UINT32_MAX;
}

void ClockService::set_use_24_hour(bool enabled) {
    use_24_hour_ = enabled;
    save_retained_state();
    last_draw_key_ = UINT32_MAX;
}

void ClockService::set_time_of_day(uint8_t hours, uint8_t minutes, uint8_t seconds) {
    has_time_ = true;
    has_epoch_ = false;

    // Build a synthetic POSIX time so gettimeofday() ticks from this point.
    // Offset by tz so that seconds_of_day() gives the correct local time.
    uint32_t day_seconds = static_cast<uint32_t>(hours % 24U) * 3600U +
                           static_cast<uint32_t>(minutes % 60U) * 60U +
                           static_cast<uint32_t>(seconds % 60U);
    time_t synthetic = static_cast<time_t>(day_seconds) +
                       static_cast<time_t>(tz_offset_minutes_) * 60 +
                       86400 * 2;  // keep above kManualTimeMinSec in every timezone
    struct timeval tv {};
    tv.tv_sec = synthetic;
    tv.tv_usec = 0;
    settimeofday(&tv, nullptr);

    save_retained_state();
    last_draw_key_ = UINT32_MAX;
}

void ClockService::set_from_epoch_ms(uint64_t epoch_ms_value, int16_t tz_offset_minutes) {
    tz_offset_minutes_ = tz_offset_minutes;
    has_time_ = true;
    has_epoch_ = true;

    set_system_time(epoch_ms_value);
    update_tz_env();

    save_retained_state();
    last_draw_key_ = UINT32_MAX;
}

uint32_t ClockService::seconds_of_day() const {
    if (!has_time_) {
        return 0;
    }
    time_t now = time(nullptr);
    struct tm tm_value;
    localtime_r(&now, &tm_value);
    return static_cast<uint32_t>(tm_value.tm_hour * 3600 + tm_value.tm_min * 60 + tm_value.tm_sec);
}

void ClockService::format_time(char* out, size_t out_size) const {
    if (out_size == 0) return;
    if (!has_time_) {
        out[0] = '\0';
        return;
    }
    const uint32_t sod = seconds_of_day();
    unsigned hh = sod / 3600U;
    const unsigned mm = (sod % 3600U) / 60U;
    if (use_24_hour_) {
        std::snprintf(out, out_size, "%02u:%02u", hh, mm);
    } else {
        hh %= 12U;
        std::snprintf(out, out_size, "%u:%02u", hh == 0 ? 12U : hh, mm);
    }
}

uint64_t ClockService::epoch_ms() const {
    if (!has_epoch_) {
        return 0;
    }
    return read_system_time_ms();
}

std::string ClockService::status_string(bool ble_connected) const {
    const uint32_t sod = seconds_of_day();
    const uint8_t hh = sod / 3600U;
    const uint8_t mm = (sod % 3600U) / 60U;
    const uint8_t ss = sod % 60U;
    char buf[96];
    std::snprintf(buf, sizeof(buf), "clock:%s %02u:%02u:%02u tz=%d fmt=%s ble=%s",
                  enabled_ ? "on" : "off", hh, mm, ss, tz_offset_minutes_,
                  use_24_hour_ ? "24" : "12", ble_connected ? "1" : "0");
    return buf;
}

void ClockService::draw(DisplayBackend& display, bool ble_connected, int battery_bars) {
    ui::ClockView v;
    v.has_time = has_time_;
    v.use_24h = use_24_hour_;
    v.ble_connected = ble_connected;
    v.battery_bars = battery_bars;
    const uint32_t sod = seconds_of_day();
    v.colon_on = (sod % 2U) == 0U;
    if (has_time_) {
        time_t now = time(nullptr);
        struct tm tm_value;
        localtime_r(&now, &tm_value);
        v.hour = tm_value.tm_hour;
        v.minute = tm_value.tm_min;
        v.weekday = tm_value.tm_wday;
        v.month = tm_value.tm_mon;
        v.mday = tm_value.tm_mday;
    }
    // Only rewrite the panel when something visible changed.
    const uint32_t draw_key = make_draw_key(sod / 60U, v.colon_on, ble_connected, v.battery_bars);
    if (draw_key == last_draw_key_) {
        return;
    }
    last_draw_key_ = draw_key;
    ui::draw_clock(display, v);
}

}  // namespace pipo
