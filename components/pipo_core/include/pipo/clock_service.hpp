#pragma once

#include "pipo/display_backend.hpp"

#include <cstddef>
#include <cstdint>
#include <string>

namespace pipo {

class ClockService {
  public:
    void restore(bool enabled, bool use24, int16_t tz_offset, uint64_t epoch_ms, uint32_t manual_sec);
    void set_enabled(bool enabled);
    bool enabled() const { return enabled_; }
    bool has_time() const { return has_time_; }
    // "14:37" (or "2:37" in 12-hour mode); "" before the time is set.
    void format_time(char* out, size_t out_size) const;
    void set_use_24_hour(bool enabled);
    bool use_24_hour() const { return use_24_hour_; }
    void set_time_of_day(uint8_t hours, uint8_t minutes, uint8_t seconds);
    void set_from_epoch_ms(uint64_t epoch_ms, int16_t tz_offset_minutes);
    uint32_t seconds_of_day() const;
    uint64_t epoch_ms() const;
    int16_t tz_offset() const { return tz_offset_minutes_; }
    std::string status_string(bool ble_connected) const;
    // battery_bars (0-4) < 0 hides the battery indicator. Cheap when nothing changed.
    void draw(DisplayBackend& display, bool ble_connected, int battery_bars);
    // Force the next draw() to repaint, e.g. after another screen used the panel.
    void invalidate() { last_draw_key_ = UINT32_MAX; }

  private:
    uint32_t make_draw_key(uint32_t minute_of_day, bool colon_on, bool ble_connected, int battery_bars) const;
    void save_retained_state();
    void update_tz_env() const;

    bool enabled_ = false;
    bool has_time_ = false;
    bool has_epoch_ = false;
    bool use_24_hour_ = true;
    int16_t tz_offset_minutes_ = 0;
    uint32_t last_draw_key_ = UINT32_MAX;
};

}  // namespace pipo
