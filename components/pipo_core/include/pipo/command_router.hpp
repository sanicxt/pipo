#pragma once

#include "pipo/battery_service.hpp"
#include "pipo/ble_service.hpp"
#include "pipo/buzzer_service.hpp"
#include "pipo/clock_service.hpp"
#include "pipo/gesture_service.hpp"
#include "pipo/hardware_status.hpp"
#include "pipo/mochi_eyes_engine.hpp"
#include "pipo/notification_overlay.hpp"
#include "pipo/power_service.hpp"
#include "pipo/preferences.hpp"
#include "pipo/shuffle_service.hpp"
#include "pipo/display_backend.hpp"
#include "pipo/config.hpp"
#include "pipo/wifi_time_sync_service.hpp"

#include <functional>
#include <string>

namespace pipo {

class CommandRouter {
  public:
    CommandRouter(Preferences& preferences,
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
                  WifiTimeSyncService& wifi);

    std::string handle(std::string cmd, uint32_t now_ms, bool is_manual = true);
    void set_notif_overlay(NotificationOverlay* notif);
    void set_battery(BatteryService* battery) { battery_ = battery; }
    void set_runtime_config(const BoardConfig* config) { runtime_config_ = config; }
    void set_buzzer_callback(std::function<void(bool)> cb) { buzzer_cb_ = std::move(cb); }
    void set_sleep_callback(std::function<void()> cb) { sleep_cb_ = std::move(cb); }
    // Asked before a command that gives something private away. True: a tap
    // on Pipo's head is needed first, and the command will be run again then.
    void set_confirm_callback(std::function<bool(const std::string& cmd)> cb) { confirm_cb_ = std::move(cb); }
    uint32_t notif_duration_ms() const { return notif_duration_ms_; }
    // The expression on screen, by command name, whoever chose it (app,
    // shuffle or a gesture reaction). Reported in sync and as "face=".
    const std::string& face() const { return face_; }

  private:
    std::string dispatch(const std::string& cmd, uint32_t now_ms, bool is_manual);
    std::string handle_settings(const std::string& params, uint32_t now_ms);
    std::string handle_shuffle(const std::string& params);
    std::string handle_display(const std::string& params);
    std::string handle_clock(const std::string& params, uint32_t now_ms);
    std::string sync_json(uint32_t now_ms) const;
    std::string hw_json() const;
    std::string hw_props_json() const;
    void reset_effects();

    std::string face_ = "neutral";
    Preferences& preferences_;
    DisplayPanel& display_config_;
    DisplayBackend& display_;
    MochiEyesEngine& eyes_;
    GestureService& gestures_;
    ShuffleService& shuffle_;
    ClockService& clock_;
    PowerService& power_;
    BleService& ble_;
    BuzzerService& buzzer_;
    const HardwareStatus& hw_;
    WifiTimeSyncService& wifi_;
    bool mpu_verbose_ = false;
    bool reacting_ = false;
    NotificationOverlay* notif_overlay_ = nullptr;
    BatteryService* battery_ = nullptr;
    const BoardConfig* runtime_config_ = nullptr;
    uint32_t notif_duration_ms_ = 5000;
    std::function<void(bool)> buzzer_cb_;
    std::function<void()> sleep_cb_;
    std::function<bool(const std::string&)> confirm_cb_;
};

}  // namespace pipo
