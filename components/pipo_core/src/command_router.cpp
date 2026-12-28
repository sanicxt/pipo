#include "pipo/command_router.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <vector>

#include "esp_app_desc.h"
#include "esp_system.h"

namespace pipo {

namespace {

std::string trim(std::string value) {
    auto not_space = [](unsigned char c) { return !std::isspace(c); };
    value.erase(value.begin(), std::find_if(value.begin(), value.end(), not_space));
    value.erase(std::find_if(value.rbegin(), value.rend(), not_space).base(), value.end());
    return value;
}

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

bool starts_with(const std::string& value, const char* prefix) {
    return value.rfind(prefix, 0) == 0;
}

std::vector<std::string> split(const std::string& text, char delim) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= text.size()) {
        const size_t pos = text.find(delim, start);
        const std::string item = (pos == std::string::npos) ? text.substr(start) : text.substr(start, pos - start);
        out.push_back(item);
        if (pos == std::string::npos) break;
        start = pos + 1;
    }
    return out;
}

// snprintf-based integer formatting instead of std::to_string: the latter pulls
// the whole C++ <locale> machinery (~92KB) into the firmware. These ACK strings
// are never parsed by the web client, so the exact format doesn't matter.
std::string itos(long value) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%ld", value);
    return std::string(buf);
}

// Why the chip last restarted; "brownout" means the supply sagged (WiFi or
// a weak cell), "crash" and "watchdog" point at the firmware.
const char* reset_reason_name() {
    switch (esp_reset_reason()) {
        case ESP_RST_POWERON: return "power-on";
        case ESP_RST_SW: return "restart";
        case ESP_RST_BROWNOUT: return "brownout";
        case ESP_RST_PANIC: return "crash";
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT: return "watchdog";
        case ESP_RST_DEEPSLEEP: return "wake";
        case ESP_RST_EXT: return "reset pin";
        case ESP_RST_USB: return "usb";
        default: return "other";
    }
}

int wifi_mode_int(const std::string& mode) {
    return mode == "on" ? 1 : 0;
}

std::string wifi_mode_str(int value) {
    return value == 1 ? "on" : "off";
}

const char* const kTransitionNames[] = {"auto", "morph", "slide", "turn", "wipe"};
constexpr int kTransitionCount = 5;

int transition_from_name(const std::string& name) {
    for (int i = 0; i < kTransitionCount; ++i) {
        if (name == kTransitionNames[i]) return i;
    }
    return -1;
}

std::string json_escape(const std::string& in) {
    std::string out;
    out.reserve(in.size() + 4);
    for (char c : in) {
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (static_cast<unsigned char>(c) < 0x20) {
            char esc[8];
            std::snprintf(esc, sizeof(esc), "\\u%04x", static_cast<unsigned>(static_cast<unsigned char>(c)));
            out += esc;
        } else out += c;
    }
    return out;
}

// False for anything that isn't a finite number, so NaN never reaches the
// springs or NVS. Setters clamp the range.
bool parse_float(const std::string& text, float* out) {
    char* end = nullptr;
    const float v = std::strtof(text.c_str(), &end);
    if (end == text.c_str() || !std::isfinite(v)) return false;
    *out = v;
    return true;
}

int parse_int(const std::string& text, int lo, int hi) {
    return std::clamp(std::atoi(text.c_str()), lo, hi);
}

}  // namespace

CommandRouter::CommandRouter(Preferences& preferences,
                             DisplayPanel& display_config,
                             DisplayBackend& display,
                             MochiEyesEngine& eyes,
                             GestureService& gestures,
                             ShuffleService& shuffle,
                             ClockService& clock,
                             PowerService& power,
                             BleService& ble,
                             BuzzerService& buzzer,
                             const HardwareStatus& hw,
                             WifiTimeSyncService& wifi)
    : preferences_(preferences),
      display_config_(display_config),
      display_(display),
      eyes_(eyes),
      gestures_(gestures),
      shuffle_(shuffle),
      clock_(clock),
      power_(power),
      ble_(ble),
      buzzer_(buzzer),
      hw_(hw),
      wifi_(wifi) {
    notif_duration_ms_ = preferences_.getUInt("notif_nd", 5000);
}

void CommandRouter::set_notif_overlay(NotificationOverlay* notif) {
    notif_overlay_ = notif;
}

void CommandRouter::reset_effects() {
    clock_.set_enabled(false);
    eyes_.reset_emotions();
    eyes_.set_curiosity(false);
    eyes_.set_hflicker(false, 0);
    eyes_.set_vflicker(false, 0);
    eyes_.set_sweat(false);
    eyes_.set_idle_mode(false);
    eyes_.set_eyebrows(false);
    eyes_.set_knocked(false);
    eyes_.set_position(0);
    eyes_.set_breathing(preferences_.getBool("br_en", true), eyes_.get_breathing_intensity(), eyes_.get_breathing_speed());
}

std::string CommandRouter::sync_json(uint32_t now_ms) const {
    // On the heap: the main task stack is only 8 KB and this has outgrown 2 KB.
    std::string out(3072, '\0');
    char* buf = out.data();
    const unsigned ble_window_ms = static_cast<unsigned>(std::max<uint32_t>(20000U, preferences_.getUInt("ble_win", 60000)));
    const std::string ssid_safe = json_escape(wifi_.ssid());
    const std::string status_safe = json_escape(wifi_.last_status());
    // The app compares this with its latest GitHub release to offer updates.
    const std::string fw_safe = json_escape(esp_app_get_description()->version);
    const int bars = battery_ != nullptr ? battery_->bars() : -1;
    std::snprintf(
        buf, out.size(),
        "{\"type\":\"sync\",\"fw\":\"%s\",\"face\":\"%s\",\"settings\":{\"ew\":%d,\"eh\":%d,\"es\":%d,\"er\":%d,\"mw\":%d,\"bi\":%d,\"gs\":%d,\"os\":%d,\"ss\":%d,\"ct\":%u,\"td\":%u,\"nd\":%u,\"wm\":%d,\"st\":%u,\"so\":%u,\"tr\":%d,\"dp\":%d,\"ee\":%d},"
        "\"display\":{\"type\":\"%s\",\"addr\":\"0x%02X\"},"
        "\"state\":{\"shuf\":%d,\"mpu\":%d,\"clk\":%d},"
        "\"clock\":{\"on\":%d,\"tz\":%d,\"sec\":%u,\"fmt\":%d},"
        "\"shuffle\":{\"emin\":%u,\"emax\":%u,\"nmin\":%u,\"nmax\":%u},"
        "\"breathing\":{\"on\":%d,\"i\":\"%.2f\",\"s\":\"%.2f\"},"
        "\"ble\":{\"win\":%u},"
        "\"battery\":{\"on\":%d,\"mv\":%d,\"bars\":%d,\"pct\":%d},"
        "\"gesture\":%s,\"hardware\":{\"display\":%d,\"gyro\":%d,\"buzzer\":%d,\"touch\":%d,\"power\":%d,\"battery\":%d,\"reset\":\"%s\",\"props\":%s},"
        "\"wifi\":{\"ssid\":\"%s\",\"status\":\"%s\"}}",
        fw_safe.c_str(), face_.c_str(),
        eyes_.eye_width(), eyes_.eye_height(), eyes_.space_between(), eyes_.border_radius(), eyes_.mouth_width(),
        static_cast<int>(preferences_.getInt("bi", 3)), static_cast<int>(preferences_.getInt("gs", 6)), static_cast<int>(preferences_.getInt("os", 12)), static_cast<int>(preferences_.getInt("ss", 10)),
        static_cast<unsigned>(preferences_.getUInt("disp_con", 0x7f)),
        static_cast<unsigned>(power_.hold_ms()),
        static_cast<unsigned>(notif_duration_ms_),
        wifi_mode_int(preferences_.getString("wifi_mode", "off")),
        // Same default as Application: 30 min on a battery, never on USB.
        static_cast<unsigned>(preferences_.getUInt(
            "sleep_timer", runtime_config_ != nullptr && runtime_config_->has_battery ? 30 : 0)),
        static_cast<unsigned>(preferences_.getUInt("scr_off", 0)),
        eyes_.transition_style(), static_cast<int>(eyes_.depth_amount() * 100.0f + 0.5f), eyes_.eye_edges(),
        display_config_.driver == PanelDriver::kSsd1306 ? "ssd1306" : "sh1106", display_config_.i2c_address,
        shuffle_.enabled() ? 1 : 0, mpu_verbose_ ? 1 : 0, clock_.enabled() ? 1 : 0,
        clock_.enabled() ? 1 : 0, clock_.tz_offset(), static_cast<unsigned>(clock_.seconds_of_day()), clock_.use_24_hour() ? 24 : 12,
        static_cast<unsigned>(shuffle_.expr_min_ms() / 1000U), static_cast<unsigned>(shuffle_.expr_max_ms() / 1000U), static_cast<unsigned>(shuffle_.neutral_min_ms() / 1000U), static_cast<unsigned>(shuffle_.neutral_max_ms() / 1000U),
        eyes_.get_breathing_enabled() ? 1 : 0, eyes_.get_breathing_intensity(), eyes_.get_breathing_speed(),
        ble_window_ms,
        battery_ != nullptr && battery_->enabled() ? 1 : 0, battery_ != nullptr ? battery_->millivolts() : 0, bars,
        // pct = bars x 25 for apps from before bars.
        bars >= 0 ? bars * 100 / BatteryService::kMaxBars : -1,
        gestures_.settings_json().c_str(),
        static_cast<int>(hw_.display), static_cast<int>(hw_.gyro),
        static_cast<int>(hw_.buzzer), static_cast<int>(hw_.touch),
        static_cast<int>(hw_.power), static_cast<int>(hw_.battery),
        reset_reason_name(), hw_props_json().c_str(),
        ssid_safe.c_str(), status_safe.c_str());
    out.resize(std::strlen(buf));
    return out;
}

std::string CommandRouter::hw_props_json() const {
    if (runtime_config_ == nullptr) return "{}";
    const BoardConfig& c = *runtime_config_;
    const char* touch_mode = c.touch_mode == TouchMode::kOff     ? "off"
                             : c.touch_mode == TouchMode::kFixed ? "fixed"
                                                                 : "detect";
    char buf[448];
    std::snprintf(buf, sizeof(buf),
                  "{\"board\":\"%s\",\"panel\":\"%s\",\"addr\":\"0x%02X\",\"w\":%d,\"h\":%d,\"sda\":%d,\"scl\":%d,"
                  "\"imu\":\"%s\",\"touch_mode\":\"%s\",\"touch_pin\":%d,\"power_rail_pin\":%d,"
                  "\"buzzer_pin\":%d,\"status_led_pin\":%d,\"battery_adc_pin\":%d,\"battery\":%d,\"battery_divider_ratio\":%.2f}",
                  c.board_name,
                  c.display.driver == PanelDriver::kSsd1306 ? "ssd1306" : "sh1106",
                  c.display.i2c_address, c.display.width, c.display.height,
                  c.display.sda_pin, c.display.scl_pin, gestures_.imu_name(), touch_mode,
                  c.touch_pin == 255 ? -1 : static_cast<int>(c.touch_pin),
                  c.power_rail_pin, c.buzzer_pin, c.status_led_pin,
                  c.has_battery_gauge ? c.battery_adc_pin : -1,  // -1 = no battery gauge
                  c.has_battery ? 1 : 0,
                  static_cast<double>(c.battery_divider_ratio));
    return buf;
}

std::string CommandRouter::hw_json() const {
    char buf[544];
    std::snprintf(buf, sizeof(buf),
                  "{\"type\":\"hw\",\"display\":%d,\"gyro\":%d,\"buzzer\":%d,\"touch\":%d,\"power\":%d,\"battery\":%d,"
                  "\"reset\":\"%s\",\"props\":%s}",
                  static_cast<int>(hw_.display), static_cast<int>(hw_.gyro),
                  static_cast<int>(hw_.buzzer), static_cast<int>(hw_.touch),
                  static_cast<int>(hw_.power), static_cast<int>(hw_.battery),
                  reset_reason_name(), hw_props_json().c_str());
    return buf;
}

std::string CommandRouter::handle_settings(const std::string& params, uint32_t now_ms) {
    if (params.empty()) {
        return sync_json(now_ms);
    }
    for (const auto& token_raw : split(params, ',')) {
        const auto token = trim(token_raw);
        const auto eq = token.find('=');
        if (eq == std::string::npos) continue;
        const auto key = token.substr(0, eq);
        int value = std::atoi(token.substr(eq + 1).c_str());
        if (key == "ew") {
            value = std::clamp(value, 4, 64);
            eyes_.set_width(value, value);
            preferences_.putInt("ew", value);
        } else if (key == "eh") {
            value = std::clamp(value, 4, 64);
            eyes_.set_height(value, value);
            preferences_.putInt("eh", value);
        } else if (key == "es") {
            value = std::clamp(value, 0, 60);
            eyes_.set_space_between(value);
            preferences_.putInt("es", value);
        } else if (key == "er") {
            value = std::clamp(value, 0, 32);
            eyes_.set_border_radius(value, value);
            preferences_.putInt("er", value);
        } else if (key == "mw") {
            value = std::clamp(value, 4, 60);
            eyes_.set_mouth_size(value, 6);
            preferences_.putInt("mw", value);
        } else if (key == "td") {
            power_.set_hold_ms(static_cast<uint32_t>(std::max(0, value)));
            preferences_.putUInt("touch_ms", power_.hold_ms());
        } else if (key == "bi") {
            value = std::clamp(value, 1, 60);
            eyes_.set_autoblinker(true, static_cast<float>(value), 3.0f);
            preferences_.putInt("bi", value);
        } else if (key == "gs") {
            value = std::clamp(value, 1, 30);
            eyes_.setGazeSpeed(static_cast<float>(value));
            preferences_.putInt("gs", value);
        } else if (key == "os") {
            value = std::clamp(value, 1, 60);
            eyes_.setOpennessSpeed(static_cast<float>(value));
            preferences_.putInt("os", value);
        } else if (key == "ss") {
            value = std::clamp(value, 1, 60);
            eyes_.setSquishSpeed(static_cast<float>(value));
            preferences_.putInt("ss", value);
        } else if (key == "nd") {
            notif_duration_ms_ = static_cast<uint32_t>(std::clamp(value, 1000, 60000));
            preferences_.putUInt("notif_nd", notif_duration_ms_);
        } else if (key == "wm") {
            if (value == 0 || value == 1) {
                preferences_.putString("wifi_mode", wifi_mode_str(value).c_str());
            }
        } else if (key == "tr") {
            if (value >= 0 && value < kTransitionCount) {
                eyes_.set_transition_style(value);
                preferences_.putUInt("tr", static_cast<uint32_t>(value));
            }
        } else if (key == "dp") {
            if (value >= 0 && value <= 100) {
                eyes_.set_depth_amount(value / 100.0f);
                preferences_.putUInt("dep", static_cast<uint32_t>(value));
            }
        } else if (key == "ee") {
            if (value >= 0 && value <= 2) {
                eyes_.set_eye_edges(value);
                preferences_.putUInt("ee", static_cast<uint32_t>(value));
            }
        } else if (key == "st") {
            if (value >= 0 && value <= 120) {
                preferences_.putUInt("sleep_timer", static_cast<uint32_t>(value));
            }
        } else if (key == "so") {
            if (value >= 0 && value <= 60) {
                preferences_.putUInt("scr_off", static_cast<uint32_t>(value));
            }
        }
    }
    return "OK";
}

std::string CommandRouter::handle_shuffle(const std::string& params) {
    if (params.empty()) {
        char buf[96];
        std::snprintf(buf, sizeof(buf), "Shuffle: %s\nexpr=%u-%us\nneutral=%u-%us",
                      shuffle_.enabled() ? "ON" : "OFF",
                      static_cast<unsigned>(shuffle_.expr_min_ms() / 1000U), static_cast<unsigned>(shuffle_.expr_max_ms() / 1000U),
                      static_cast<unsigned>(shuffle_.neutral_min_ms() / 1000U), static_cast<unsigned>(shuffle_.neutral_max_ms() / 1000U));
        return buf;
    }
    for (const auto& token_raw : split(params, ',')) {
        const auto token = trim(token_raw);
        if (token == "on" || token == "1") {
            shuffle_.set_enabled(true);
        } else if (token == "off" || token == "0") {
            shuffle_.set_enabled(false);
        } else if (token == "quick") {
            shuffle_.set_expr_range(1000, 2000);
            shuffle_.set_neutral_range(500, 1500);
            shuffle_.set_enabled(true);
        } else if (token == "slow") {
            shuffle_.set_expr_range(4000, 8000);
            shuffle_.set_neutral_range(3000, 6000);
            shuffle_.set_enabled(true);
        } else if (starts_with(token, "expr=") || starts_with(token, "e=")) {
            const auto eq = token.find('=');
            const std::string value = token.substr(eq + 1);
            const auto dash = value.find('-');
            uint32_t min_s = 1;
            uint32_t max_s = 1;
            if (dash != std::string::npos) {
                min_s = static_cast<uint32_t>(parse_int(value.substr(0, dash), 1, 3600));
                max_s = static_cast<uint32_t>(parse_int(value.substr(dash + 1), static_cast<int>(min_s), 3600));
            } else {
                min_s = static_cast<uint32_t>(parse_int(value, 1, 3600));
                max_s = min_s;
            }
            shuffle_.set_expr_range(min_s * 1000U, max_s * 1000U);
        } else if (starts_with(token, "neutral=") || starts_with(token, "n=")) {
            const auto eq = token.find('=');
            const std::string value = token.substr(eq + 1);
            const auto dash = value.find('-');
            uint32_t min_s = 1;
            uint32_t max_s = 1;
            if (dash != std::string::npos) {
                min_s = static_cast<uint32_t>(parse_int(value.substr(0, dash), 1, 3600));
                max_s = static_cast<uint32_t>(parse_int(value.substr(dash + 1), static_cast<int>(min_s), 3600));
            } else {
                min_s = static_cast<uint32_t>(parse_int(value, 1, 3600));
                max_s = min_s;
            }
            shuffle_.set_neutral_range(min_s * 1000U, max_s * 1000U);
        }
    }
    preferences_.putBool("shuf_en", shuffle_.enabled());
    preferences_.putUInt("shuf_emin", shuffle_.expr_min_ms());
    preferences_.putUInt("shuf_emax", shuffle_.expr_max_ms());
    preferences_.putUInt("shuf_nmin", shuffle_.neutral_min_ms());
    preferences_.putUInt("shuf_nmax", shuffle_.neutral_max_ms());
    return handle_shuffle("");
}

std::string CommandRouter::handle_display(const std::string& params) {
    if (starts_with(params, "type=") || starts_with(params, "addr=")) {
        // The panel is fixed per hardware version in config.hpp.
        return "display:type/addr are set in firmware";
    }
    if (starts_with(params, "contrast=")) {
        const int value = std::atoi(params.substr(9).c_str());
        if (value >= 0 && value <= 255) {
            display_.set_contrast(static_cast<uint8_t>(value));
            preferences_.putUInt("disp_con", static_cast<uint32_t>(value));
            return "display:contrast=" + itos(value) + " saved";
        }
        return "display:contrast invalid. Use 0-255";
    }
    if (params == "test") {
        display_.clear();
        display_.set_font_medium();
        display_.draw_text(20, 26, "DISPLAY");
        display_.draw_text(35, 48, "TEST");
        display_.send_buffer();
        return "display:test complete";
    }
    if (params == "clear") {
        display_.clear();
        display_.send_buffer();
        return "display:clear";
    }
    if (params == "info") {
        char buf[128];
        std::snprintf(buf, sizeof(buf), "Display: %s @ 0x%02X (%dx%d)", display_config_.driver == PanelDriver::kSsd1306 ? "SSD1306" : "SH1106", display_config_.i2c_address, display_.width(), display_.height());
        return buf;
    }
    return "display: usage - contrast=<0-255>, test, clear, info";
}

std::string CommandRouter::handle_clock(const std::string& params, uint32_t now_ms) {
    if (params.empty()) return clock_.status_string(ble_.connected());
    if (params == "on") {
        clock_.set_enabled(true);
        preferences_.putBool("clk_on", true);
        return clock_.status_string(ble_.connected());
    }
    if (params == "off") {
        clock_.set_enabled(false);
        preferences_.putBool("clk_on", false);
        return clock_.status_string(ble_.connected());
    }
    if (starts_with(params, "fmt=")) {
        const int fmt = std::atoi(params.substr(4).c_str());
        if (fmt == 12 || fmt == 24) {
            clock_.set_use_24_hour(fmt == 24);
            preferences_.putBool("clk_24", fmt == 24);
            return clock_.status_string(ble_.connected());
        }
        return "clock:fmt invalid. Use 12 or 24";
    }
    if (starts_with(params, "sync=")) {
        const auto value = params.substr(5);
        const auto comma = value.find(',');
        const uint64_t epoch = std::strtoull(value.substr(0, comma).c_str(), nullptr, 10);
        const int16_t tz = comma == std::string::npos ? 0 : static_cast<int16_t>(parse_int(value.substr(comma + 1), -840, 840));
        clock_.set_from_epoch_ms(epoch, tz);
        preferences_.putULong64("clk_epoch", epoch);
        preferences_.putInt("clk_tz", tz);
        preferences_.putUInt("clk_sec", clock_.seconds_of_day());
        return clock_.status_string(ble_.connected());
    }
    if (starts_with(params, "set=")) {
        const auto parts = split(params.substr(4), ':');
        if (parts.size() < 2) return "clock:set invalid. Use HH:MM or HH:MM:SS";
        const int hh = std::atoi(parts[0].c_str());
        const int mm = std::atoi(parts[1].c_str());
        const int ss = parts.size() > 2 ? std::atoi(parts[2].c_str()) : 0;
        if (hh < 0 || hh > 23 || mm < 0 || mm > 59 || ss < 0 || ss > 59) return "clock:set invalid. Use HH:MM or HH:MM:SS";
        clock_.set_time_of_day(static_cast<uint8_t>(hh), static_cast<uint8_t>(mm), static_cast<uint8_t>(ss));
        // 0 means "never set", so midnight is stored as 24:00:00.
        const uint32_t sec = hh * 3600U + mm * 60U + ss;
        preferences_.putUInt("clk_sec", sec == 0 ? 86400U : sec);
        preferences_.putULong64("clk_epoch", 0);
        return clock_.status_string(ble_.connected());
    }
    return "clock: usage - on, off, set=HH:MM[:SS], sync=EPOCH_MS[,TZ], fmt=12|24";
}

std::string CommandRouter::handle(std::string cmd, uint32_t now_ms, bool is_manual) {
    std::string response = dispatch(cmd, now_ms, is_manual);
    if (starts_with(response, "Expression: ")) {
        std::string name = lower(trim(cmd));
        name = name.substr(0, name.find_first_of(" :"));
        if (name == "dizzy") name = "knocked";
        if (name == "normal" || name == "reset") name = "neutral";
        face_ = name;
    } else if (response == "Action: UwU") {
        face_ = "uwu";  // these two stay until the next expression
    } else if (response == "Action: XD") {
        face_ = "xd";
    } else if (response == "Mode: Idle") {
        face_ = "neutral";
    }
    return response;
}

std::string CommandRouter::dispatch(const std::string& raw, uint32_t now_ms, bool is_manual) {
    std::string cmd = trim(raw);
    if (cmd.empty()) return "Empty command";
    const std::string original = cmd;
    cmd = lower(cmd);

    auto set_expression = [&](int mood, int gaze, int mouth_type) {
        reset_effects();
        eyes_.set_mood(mood);
        eyes_.set_position(gaze);
        eyes_.set_mouth_type(mouth_type);
        if (is_manual) shuffle_.reset();
    };

    if (cmd == "happy") { set_expression(HAPPY, 0, 1); eyes_.setExpression(EXPR_HAPPY); return "Expression: Happy"; }
    if (cmd == "sad") { set_expression(TIRED, 0, 2); eyes_.setExpression(EXPR_SAD); return "Expression: Sad"; }
    if (cmd == "angry") { set_expression(ANGRY, 0, 5); eyes_.setExpression(EXPR_ANGRY); return "Expression: Angry"; }
    if (cmd == "love") { set_expression(DEFAULT, 0, 3); eyes_.setExpression(EXPR_NORMAL); eyes_.anim_love(); return "Expression: Love"; }
    if (cmd == "surprised") { set_expression(DEFAULT, 0, 4); eyes_.setExpression(EXPR_SURPRISED); eyes_.blink(); return "Expression: Surprised"; }
    if (cmd == "confused") { set_expression(DEFAULT, 0, 4); eyes_.setExpression(EXPR_NORMAL); eyes_.anim_confused(); return "Expression: Confused"; }
    if (cmd == "sleepy") { set_expression(TIRED, POS_SW, 5); eyes_.setExpression(EXPR_SLEEPY); return "Expression: Sleepy"; }
    if (cmd == "curious") { set_expression(DEFAULT, 0, 4); eyes_.setExpression(EXPR_NORMAL); eyes_.set_curiosity(true); return "Expression: Curious"; }
    if (cmd == "nervous") { set_expression(DEFAULT, 0, 9); eyes_.setExpression(EXPR_WORRIED); eyes_.set_sweat(true); eyes_.set_curiosity(true); return "Expression: Nervous"; }
    if (cmd == "knocked" || cmd == "dizzy") { reset_effects(); eyes_.set_knocked(true); return "Expression: Knocked"; }
    if (cmd == "neutral" || cmd == "normal" || cmd == "reset") { set_expression(DEFAULT, 0, 1); eyes_.setExpression(EXPR_NORMAL); return "Expression: Neutral"; }
    if (cmd == "idle") { set_expression(DEFAULT, 0, 1); eyes_.setExpression(EXPR_NORMAL); eyes_.set_idle_mode(true, 1, 2); return "Mode: Idle"; }
    if (cmd == "raised") { set_expression(DEFAULT, 0, 4); eyes_.setExpression(EXPR_NORMAL); eyes_.set_eyebrows(true); return "Expression: Raised eyebrows"; }
    // New esp32-eyes expressions
    if (cmd == "glee") { set_expression(HAPPY, 0, 7); eyes_.setExpression(EXPR_GLEE); return "Expression: Glee"; }
    if (cmd == "worried") { set_expression(DEFAULT, 0, 9); eyes_.setExpression(EXPR_WORRIED); return "Expression: Worried"; }
    if (cmd == "focused") { set_expression(DEFAULT, 0, 5); eyes_.setExpression(EXPR_FOCUSED); return "Expression: Focused"; }
    if (cmd == "annoyed") { set_expression(DEFAULT, 0, 9); eyes_.setExpression(EXPR_ANNOYED); return "Expression: Annoyed"; }
    if (cmd == "skeptic") { set_expression(DEFAULT, 0, 2); eyes_.setExpression(EXPR_SKEPTIC); return "Expression: Skeptic"; }
    if (cmd == "frustrated") { set_expression(DEFAULT, 0, 9); eyes_.setExpression(EXPR_FRUSTRATED); return "Expression: Frustrated"; }
    if (cmd == "unimpressed") { set_expression(DEFAULT, 0, 2); eyes_.setExpression(EXPR_UNIMPRESSED); return "Expression: Unimpressed"; }
    if (cmd == "suspicious") { set_expression(DEFAULT, 0, 4); eyes_.setExpression(EXPR_SUSPICIOUS); return "Expression: Suspicious"; }
    if (cmd == "squint") { set_expression(DEFAULT, 0, 4); eyes_.setExpression(EXPR_SQUINT); return "Expression: Squint"; }
    if (cmd == "furious") { set_expression(ANGRY, 0, 9); eyes_.setExpression(EXPR_FURIOUS); return "Expression: Furious"; }
    if (cmd == "scared") { set_expression(DEFAULT, 0, 10); eyes_.setExpression(EXPR_SCARED); return "Expression: Scared"; }
    if (cmd == "awe") { set_expression(DEFAULT, 0, 10); eyes_.setExpression(EXPR_AWE); return "Expression: Awe"; }
    if (cmd == "joy") { set_expression(DEFAULT, 0, 3); eyes_.setExpression(EXPR_JOY); return "Expression: Joy"; }
    if (cmd == "serene") { set_expression(DEFAULT, 0, 1); eyes_.setExpression(EXPR_SERENE); return "Expression: Serene"; }
    if (cmd == "squeeze") { set_expression(DEFAULT, 0, 5); eyes_.setExpression(EXPR_SQUEEZE); return "Expression: Squeeze"; }
    if (cmd == "blank") { set_expression(DEFAULT, 0, 5); eyes_.setExpression(EXPR_BLANK); return "Expression: Blank"; }
    if (cmd == "sparkle") { set_expression(DEFAULT, 0, 1); eyes_.setExpression(EXPR_SPARKLE); return "Expression: Sparkle"; }
    auto set_mouth = [&](int type, const char* name) {
        eyes_.set_mouth_type(type);
        if (is_manual) shuffle_.reset();
        return std::string("Mouth: ") + name;
    };
    auto set_pos = [&](int pos, const char* name) {
        eyes_.set_position(pos);
        if (is_manual) shuffle_.reset();
        return std::string("Position: ") + name;
    };
    auto do_action = [&](auto func, const char* name) {
        func();
        if (is_manual) shuffle_.reset();
        return std::string("Action: ") + name;
    };

    if (cmd == "smile") return set_mouth(1, "Smile");
    if (cmd == "frown") return set_mouth(2, "Frown");
    if (cmd == "open") return set_mouth(3, "Open");
    if (cmd == "ooo") return set_mouth(4, "Ooo");
    if (cmd == "flat") return set_mouth(5, "Flat");
    if (cmd == "uwu") return do_action([&]{ eyes_.trigger_uwu(); }, "UwU");
    if (cmd == "xd") return do_action([&]{ eyes_.trigger_xd(); }, "XD");
    if (cmd == "uwum") return set_mouth(6, "UwU");
    if (cmd == "xdm") return set_mouth(7, "XD");
    if (cmd == "smirk") return set_mouth(8, "Smirk");
    if (cmd == "zigzag") return set_mouth(9, "Zigzag");
    if (cmd == "bigo") return set_mouth(10, "Big O");
    if (starts_with(cmd, "talk")) {
        uint32_t duration = 3000;
        const auto pos = cmd.find(' ');
        if (pos != std::string::npos) duration = static_cast<uint32_t>(std::max(100, std::atoi(cmd.substr(pos + 1).c_str())));
        eyes_.start_mouth_anim(1, duration);
        return "Mouth: Talking";
    }
    if (starts_with(cmd, "chew")) {
        uint32_t duration = 2000;
        const auto pos = cmd.find(' ');
        if (pos != std::string::npos) duration = static_cast<uint32_t>(std::max(100, std::atoi(cmd.substr(pos + 1).c_str())));
        eyes_.start_mouth_anim(2, duration);
        return "Mouth: Chewing";
    }
    if (starts_with(cmd, "wobble")) {
        uint32_t duration = 2000;
        const auto pos = cmd.find(' ');
        if (pos != std::string::npos) duration = static_cast<uint32_t>(std::max(100, std::atoi(cmd.substr(pos + 1).c_str())));
        eyes_.start_mouth_anim(3, duration);
        return "Mouth: Wobbling";
    }

    if (cmd == "blink") return do_action([&]{ eyes_.blink(); }, "Blink");
    if (cmd == "wink") return do_action([&]{ eyes_.wink(true); eyes_.set_mouth_type(1); }, "Wink");
    if (cmd == "winkr") return do_action([&]{ eyes_.wink(false); eyes_.set_mouth_type(1); }, "Wink Right");
    if (cmd == "laugh") return do_action([&]{ eyes_.anim_laugh(); }, "Laugh");
    if (cmd == "cry") return do_action([&]{ eyes_.anim_cry(); }, "Cry");

    if (cmd == "center") return set_pos(0, "Center");
    if (cmd == "n" || cmd == "up") return set_pos(POS_N, "North");
    if (cmd == "ne") return set_pos(POS_NE, "North-East");
    if (cmd == "e" || cmd == "right") return set_pos(POS_E, "East");
    if (cmd == "se") return set_pos(POS_SE, "South-East");
    if (cmd == "s" || cmd == "down") return set_pos(POS_S, "South");
    if (cmd == "sw") return set_pos(POS_SW, "South-West");
    if (cmd == "w" || cmd == "left") return set_pos(POS_W, "West");
    if (cmd == "nw") return set_pos(POS_NW, "North-West");

    if (cmd == "sweat") { eyes_.set_sweat(true); return "Sweat: ON"; }
    if (cmd == "cyclops") { eyes_.set_cyclops(true); return "Cyclops: ON"; }
    if (cmd == "br:") {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "br:%s i=%.2f s=%.2f", eyes_.get_breathing_enabled() ? "on" : "off", eyes_.get_breathing_intensity(), eyes_.get_breathing_speed());
        return buf;
    }
    if (starts_with(cmd, "br=")) { const bool on = std::atoi(cmd.substr(3).c_str()) == 1; eyes_.set_breathing(on); preferences_.putBool("br_en", on); return on ? "Breathing: ON" : "Breathing: OFF"; }
    if (cmd == "br") { const bool on = !eyes_.get_breathing_enabled(); eyes_.set_breathing(on); preferences_.putBool("br_en", on); return on ? "Breathing: ON" : "Breathing: OFF"; }
    if (starts_with(cmd, "bri=")) {
        float value = 0.0f;
        if (!parse_float(cmd.substr(4), &value)) return "bri: not a number";
        eyes_.set_breathing_intensity(value);
        preferences_.putFloat("br_int", eyes_.get_breathing_intensity());
        return "Breathing intensity updated";
    }
    if (starts_with(cmd, "brs=")) {
        float value = 0.0f;
        if (!parse_float(cmd.substr(4), &value)) return "brs: not a number";
        eyes_.set_breathing_speed(value);
        preferences_.putFloat("br_spd", eyes_.get_breathing_speed());
        return "Breathing speed updated";
    }
    if (cmd == "mouth") { eyes_.set_mouth_enabled(false); return "Mouth toggled"; }
    if (cmd == "mpulog") { mpu_verbose_ = !mpu_verbose_; return mpu_verbose_ ? "MPU verbose ON" : "MPU verbose OFF"; }
    if (cmd == "mpu:") return std::string("mpu:") + gestures_.imu_power();
    if (cmd == "gdbg" || cmd == "gdbg:on" || cmd == "gdbg:off") {
        gestures_.set_debug(cmd == "gdbg" ? !gestures_.debug() : cmd == "gdbg:on");
        return gestures_.debug() ? "gdbg:on" : "gdbg:off";
    }

    // Expression transitions and 3D depth.
    if (cmd == "tr:") return std::string("tr:") + kTransitionNames[eyes_.transition_style()];
    if (starts_with(cmd, "tr:")) {
        const int style = transition_from_name(trim(cmd.substr(3)));
        if (style < 0) return "tr: usage - auto, morph, slide, turn, wipe";
        eyes_.set_transition_style(style);
        preferences_.putUInt("tr", static_cast<uint32_t>(style));
        return std::string("tr:") + kTransitionNames[style];
    }
    if (cmd == "depth:") return "depth:" + itos(static_cast<long>(eyes_.depth_amount() * 100.0f + 0.5f));
    if (starts_with(cmd, "depth:")) {
        const int value = std::atoi(cmd.substr(6).c_str());
        if (value < 0 || value > 100) return "depth: usage - 0-100";
        eyes_.set_depth_amount(value / 100.0f);
        preferences_.putUInt("dep", static_cast<uint32_t>(value));
        return "depth:" + itos(value);
    }
    if (cmd == "perf:") {
        return "perf:render avg=" + itos(static_cast<long>(eyes_.render_avg_us())) +
               "us max=" + itos(static_cast<long>(eyes_.render_max_us())) + "us";
    }
    if (starts_with(cmd, "head:")) {
        // head:<yaw>,<pitch>,<roll> in degrees; "head:" alone resets.
        float v[3] = {0.0f, 0.0f, 0.0f};
        const auto parts = split(cmd.substr(5), ',');
        for (size_t i = 0; i < parts.size() && i < 3; ++i) {
            if (parse_float(parts[i], &v[i])) v[i] = std::clamp(v[i], -90.0f, 90.0f);
        }
        eyes_.set_head_pose(v[0], v[1], v[2]);
        return "head:" + itos(static_cast<long>(v[0])) + "," + itos(static_cast<long>(v[1])) + "," + itos(static_cast<long>(v[2]));
    }

    if (starts_with(cmd, "s:") || starts_with(cmd, "set:")) return handle_settings(cmd.substr(cmd[1] == ':' ? 2 : 4), now_ms);
    if (cmd == "gs" || cmd == "gx") return cmd == "gs" ? "gs:1" : "gs:0";
    if (starts_with(cmd, "ga=")) {
        const auto params = cmd.substr(3);
        const auto pos = params.find(':');
        if (pos != std::string::npos) {
            if (!gestures_.set_action(std::atoi(params.substr(0, pos).c_str()), trim(params.substr(pos + 1)))) {
                return "ga:err";
            }
            preferences_.putString("ga", gestures_.actions_csv());
            return "ga:ok";
        }
        return "ga:err";
    }
    if (starts_with(cmd, "ginv=")) {
        const bool inv = std::atoi(cmd.substr(5).c_str()) == 1;
        gestures_.set_inverted(inv);
        preferences_.putBool("ginv", inv);
        return inv ? "ginv=1" : "ginv=0";
    }
    if (starts_with(cmd, "gm=")) {
        const bool on = std::atoi(cmd.substr(3).c_str()) == 1;
        gestures_.set_matching_enabled(on);
        preferences_.putBool("gm", on);
        if (buzzer_cb_) buzzer_cb_(on);
        return on ? "gm=1" : "gm=0";
    }
    if (cmd == "gc") return "gc:ok";
    if (cmd == "gi") return gestures_.list_json();
    if (cmd == "gs:") return gestures_.settings_json();
    if (starts_with(cmd, "grt=")) {
        gestures_.set_reaction_time(static_cast<uint32_t>(parse_int(cmd.substr(4), 0, 60000)));
        preferences_.putUInt("grt", gestures_.reaction_time_ms());
        return "rt=" + itos(gestures_.reaction_time_ms());
    }
    if (starts_with(cmd, "gcf=")) {
        gestures_.set_confidence(static_cast<uint32_t>(parse_int(cmd.substr(4), 0, 100)));
        preferences_.putUInt("gcf", gestures_.confidence_percent());
        return "cf=" + itos(gestures_.confidence_percent());
    }
    if (starts_with(cmd, "gcd=")) {
        gestures_.set_cooldown(static_cast<uint32_t>(parse_int(cmd.substr(4), 0, 60000)));
        preferences_.putUInt("gcd", gestures_.cooldown_ms());
        return "cd=" + itos(gestures_.cooldown_ms());
    }
    if (starts_with(cmd, "gst=")) {
        float val = 0.0f;
        if (!parse_float(cmd.substr(4), &val)) return "gst: not a number";
        gestures_.set_shake_threshold(val);
        val = gestures_.shake_threshold();
        preferences_.putFloat("gst", val);
        return "gst=" + itos(static_cast<long>(val * 1000.0f));
    }
    if (starts_with(cmd, "gpt=")) {
        float val = 0.0f;
        if (!parse_float(cmd.substr(4), &val)) return "gpt: not a number";
        gestures_.set_pat_threshold(val);
        val = gestures_.pat_threshold();
        preferences_.putFloat("gpt", val);
        return "gpt=" + itos(static_cast<long>(val * 1000.0f));
    }
    if (starts_with(cmd, "gvt=")) {
        float val = 0.0f;
        if (!parse_float(cmd.substr(4), &val)) return "gvt: not a number";
        gestures_.set_swipe_threshold(val);
        val = gestures_.swipe_threshold();
        preferences_.putFloat("gvt", val);
        return "gvt=" + itos(static_cast<long>(val * 1000.0f));
    }
    if (starts_with(cmd, "gtt=")) {
        float val = 0.0f;
        if (!parse_float(cmd.substr(4), &val)) return "gtt: not a number";
        gestures_.set_touch_threshold(val);
        val = gestures_.touch_threshold();
        preferences_.putFloat("gtt", val);
        return "gtt=" + itos(static_cast<long>(val * 1000.0f));
    }
    if (starts_with(cmd, "gtd=")) {
        float val = 0.0f;
        if (!parse_float(cmd.substr(4), &val)) return "gtd: not a number";
        gestures_.set_pickup_tilt_deg(val);
        val = gestures_.pickup_tilt_deg();
        preferences_.putFloat("gtd", val);
        return "gtd=" + itos(static_cast<long>(val * 1000.0f));
    }

    // Per-gesture calibration commands
    if (cmd == "gcal:pat" || cmd == "gcal:start=0") {
        gestures_.start_calibration(0, now_ms);
        return "gcal:pat — hold still, then perform a PAT gesture";
    }
    if (cmd == "gcal:shake" || cmd == "gcal:start=1") {
        gestures_.start_calibration(1, now_ms);
        return "gcal:shake — hold still, then perform a SHAKE gesture";
    }
    if (cmd == "gcal:swipe" || cmd == "gcal:start=2") {
        gestures_.start_calibration(2, now_ms);
        return "gcal:swipe — hold still, then perform a SWIPE gesture";
    }
    if (cmd == "gcal:pickup" || cmd == "gcal:start=3") {
        gestures_.start_calibration(3, now_ms);
        return "gcal:pickup — hold still, then perform a PICKUP gesture";
    }
    if (cmd == "gcal:stop") {
        gestures_.abort_calibration();
        return "gcal:stop — calibration aborted";
    }
    if (cmd == "gcal:status") {
        if (!gestures_.calibrating()) return "gcal:status — idle (no calibration running)";
        std::string json = gestures_.calibration_status_json();
        // Persist on completion
        if (gestures_.calibration_phase() == CalibrationPhase::kComplete) {
            int idx = gestures_.calibration_gesture_index();
            float new_thresh = gestures_.calibration_new_threshold();
            switch (idx) {
                case 0:
                    if (gestures_.mpu_available()) {
                        preferences_.putFloat("gpt", new_thresh);
                    } else {
                        preferences_.putUInt("gtn", gestures_.touch_min_taps());
                    }
                    break;
                case 1: preferences_.putFloat("gst", new_thresh); break;
                case 2: preferences_.putFloat("gvt", new_thresh); break;
                case 3: preferences_.putFloat("gtd", new_thresh); break;
            }
            gestures_.abort_calibration();
        }
        return json;
    }

    if (cmd == "ble:") return std::string("ble:win=") + itos(std::max<uint32_t>(20000U, preferences_.getUInt("ble_win", 60000)));
    if (starts_with(cmd, "ble:win=")) {
        const int window_ms = std::atoi(cmd.substr(8).c_str());
        const int clamped_ms = std::max(20000, std::min(window_ms, 600000));
        preferences_.putUInt("ble_win", static_cast<uint32_t>(clamped_ms));
        return "ble:win=" + itos(clamped_ms);
    }
    if (cmd == "ble:name") return "ble:name=" + preferences_.getString("ble_name", "Pipo");
    if (starts_with(cmd, "ble:name=")) {
        const auto name = trim(original.substr(9));
        if (name.empty()) return "ble:name: empty";
        preferences_.putString("ble_name", name);
        return "ble:name=" + name + " saved. Reconnect now; restart if not visible.";
    }
    if (cmd == "tw:") {
        const int pin = runtime_config_ != nullptr && runtime_config_->touch_pin != 255 ? runtime_config_->touch_pin : -1;
        return "tw:pin=" + itos(pin) + " active=high hold=" + itos(power_.hold_ms()) + "ms";
    }
    if (starts_with(cmd, "sh:") || starts_with(cmd, "shuffle:")) {
        const size_t prefix_len = starts_with(cmd, "shuffle:") ? 8 : 3;
        return handle_shuffle(cmd.substr(prefix_len));
    }
    if (starts_with(cmd, "display:")) return handle_display(trim(cmd.substr(8)));
    if (starts_with(cmd, "clock:")) return handle_clock(trim(cmd.substr(6)), now_ms);
    if (starts_with(cmd, "notify:")) {
        if (!notif_overlay_) return "No notification overlay";
        const auto rest = original.substr(7);  // keeps the case of names and text
        const auto first_colon = rest.find(':');
        if (first_colon == std::string::npos) {
            if (cmd == "notify:call:end" && notif_overlay_->type == NotificationType::kCall) {
                notif_overlay_->end_call(now_ms);
                return "Call dismissed";
            }
            return "notify: invalid format";
        }
        const auto type_str = lower(rest.substr(0, first_colon));
        const auto payload = rest.substr(first_colon + 1);
        const auto pipe1 = payload.find('|');
        if (type_str == "call" && lower(payload) == "end") {
            if (notif_overlay_->active && notif_overlay_->type == NotificationType::kCall) {
                notif_overlay_->end_call(now_ms);
                return "Call dismissed";
            }
            return "No active call";
        }
        if (type_str == "call") {
            if (pipe1 == std::string::npos) return "notify:call: invalid format";
            const auto app = lower(payload.substr(0, pipe1));
            const auto caller = payload.substr(pipe1 + 1);
            const uint8_t* ic = icon_for_app(app.c_str());
            notif_overlay_->show_call(caller.c_str(), ic, now_ms);
            return "Call notification shown";
        }
        if (type_str == "msg") {
            if (pipe1 == std::string::npos) return "notify:msg: invalid format";
            const auto app = lower(payload.substr(0, pipe1));
            const auto body = payload.substr(pipe1 + 1);
            const uint8_t* ic = icon_for_app(app.c_str());
            notif_overlay_->show_msg(app.c_str(), body.c_str(), ic, now_ms, notif_duration_ms_);
            return "Message notification shown";
        }
        if (type_str == "cal") {
            // icon|title|when. Older apps sent icon|when| (no title); that
            // still shows, with the when as the title.
            if (pipe1 == std::string::npos) return "notify:cal: invalid format";
            const auto app = lower(payload.substr(0, pipe1));
            const auto pipe2 = payload.find('|', pipe1 + 1);
            const auto title = payload.substr(pipe1 + 1, pipe2 == std::string::npos ? std::string::npos : pipe2 - pipe1 - 1);
            const auto when = pipe2 == std::string::npos ? std::string() : payload.substr(pipe2 + 1);
            const uint8_t* ic = icon_for_app(app.c_str());
            notif_overlay_->show_cal(title.c_str(), when.c_str(), ic, now_ms, notif_duration_ms_);
            return "Calendar notification shown";
        }
        return "notify: unknown type (use msg, call, or cal)";
    }
    if (cmd == "sleep" || cmd == "sleep:now") {
        if (!power_.can_deep_sleep()) {
            return "sleep:unavailable";
        }
        if (sleep_cb_) sleep_cb_();
        return "sleep:ok";
    }
    if (starts_with(cmd, "sleep:timer=")) {
        const int value = std::max(0, std::min(120, std::atoi(cmd.substr(12).c_str())));
        preferences_.putUInt("sleep_timer", static_cast<uint32_t>(value));
        return "sleep:timer=" + itos(value);
    }
    if (cmd == "restart" || cmd == "reboot") { esp_restart(); return "Restarting..."; }
    if (cmd == "ver" || cmd == "version") return std::string("ver=") + esp_app_get_description()->version;
    if (cmd == "music") { buzzer_.play_melody(); return "Playing: Ode to Joy (Beethoven)"; }
    if (cmd == "hw:status") return hw_json();
    if (cmd == "bat" || cmd == "bat:") {
        return battery_ != nullptr ? battery_->status_string() : "bat:off";
    }
    if (cmd == "bat:cal") {
        if (battery_ == nullptr || !battery_->enabled()) return "bat:off";
        char buf[96];
        std::snprintf(buf, sizeof(buf), "bat:cal gain=%.4f off=%.1fmV raw=%dmV mv=%dmV",
                      static_cast<double>(battery_->cal_gain()),
                      static_cast<double>(battery_->cal_offset_mv()),
                      battery_->raw_millivolts(), battery_->millivolts());
        return buf;
    }
    if (cmd == "bat:cal=reset") {
        if (battery_ == nullptr || !battery_->enabled()) return "bat:off";
        preferences_.putFloat("bat_gain", 1.0f);
        preferences_.putFloat("bat_off", 0.0f);
        battery_->set_calibration(1.0f, 0.0f);
        return "bat:cal reset";
    }
    if (starts_with(cmd, "bat:cal=")) {
        if (battery_ == nullptr || !battery_->enabled()) return "bat:off";
        const auto parts = split(cmd.substr(8), ',');
        if (parts.size() != 2) return "bat:cal usage - bat:cal=<gain>,<offset_mv> or reset";
        float gain = 0.0f, off_mv = 0.0f;
        if (!parse_float(parts[0], &gain) || !parse_float(parts[1], &off_mv) || gain < 0.5f || gain > 1.5f || off_mv < -500.0f || off_mv > 500.0f) {
            return "bat:cal out of range (gain 0.5-1.5, off -500..500mV)";
        }
        preferences_.putFloat("bat_gain", gain);
        preferences_.putFloat("bat_off", off_mv);
        battery_->set_calibration(gain, off_mv);
        char buf[80];
        std::snprintf(buf, sizeof(buf), "bat:cal saved gain=%.4f off=%.1fmV",
                      static_cast<double>(gain), static_cast<double>(off_mv));
        return buf;
    }
    if (starts_with(cmd, "wifi:ssid=")) {
        wifi_.set_ssid(original.substr(10));
        return "ssid saved";
    }
    if (starts_with(cmd, "wifi:pass=")) {
        wifi_.set_pass(original.substr(10));
        return "pass saved";
    }
    if (cmd == "wifi:sync") {
        const bool started = wifi_.sync_async(
            [this](const std::string& status) {
                ble_.notify_status(status);
                ble_.start_advertising();
            },
            [this]() { ble_.stop(true); });
        return started ? "wifi sync started" : "wifi busy";
    }
    if (cmd == "wifi:scan") {
        const bool started = wifi_.scan_async([this](const std::vector<pipo::WifiApInfo>& aps) {
            std::string out = "{\"type\":\"wifi_scan\",\"aps\":[";
            for (size_t i = 0; i < aps.size(); ++i) {
                if (i > 0) out += ',';
                out += "{\"ssid\":\"" + json_escape(aps[i].ssid) + "\",\"rssi\":" + itos(aps[i].rssi) +
                       ",\"auth\":" + itos(aps[i].authmode) + "}";
            }
            ble_.notify_status(out + "]}");
        });
        return started ? "wifi scan started" : "wifi busy";
    }
    if (cmd == "wifi:get") {
        return "{\"type\":\"wifi\",\"ssid\":\"" + json_escape(wifi_.ssid()) + "\",\"pass\":\"" +
               json_escape(wifi_.pass()) + "\"}";
    }
    if (cmd == "help" || cmd == "?") return "help";
    return "Unknown: " + cmd;
}

}  // namespace pipo
