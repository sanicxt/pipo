#pragma once

#include "pipo/battery_service.hpp"
#include "pipo/ble_service.hpp"
#include "pipo/buzzer_service.hpp"
#include "pipo/clock_service.hpp"
#include "pipo/command_router.hpp"
#include "pipo/config.hpp"
#include "pipo/display_backend.hpp"
#include "pipo/notification_overlay.hpp"
#include "pipo/gesture_service.hpp"
#include "pipo/hardware_status.hpp"
#include "pipo/wifi_time_sync_service.hpp"
#include "pipo/menu_service.hpp"
#include "pipo/mochi_eyes_engine.hpp"
#include "pipo/power_service.hpp"
#include "pipo/preferences.hpp"
#include "pipo/shuffle_service.hpp"

#include "esp_err.h"

#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

namespace pipo {

class Application {
public:
  Application();

  esp_err_t start();
  void tick();
  // How long the main loop waits before the next tick: shorter while
  // something moves, longer when idle so the CPU light-sleeps more.
  uint32_t frame_interval_ms() const { return frame_ms_; }

private:
  void open_ble_window(uint32_t now_ms, bool start_advertising);
  void enter_sleep(uint32_t now_ms);
  void reset_sleep_timer(uint32_t now_ms);
  // Someone touched, moved or used Pipo: undim, restart the sleep timer and
  // run at full frame rate for a while.
  void note_activity(uint32_t now_ms);
  void update_power_saving(uint32_t now_ms);
  void run_queued_commands(uint32_t now_ms);
  // Anyone in range can connect, so an update and the WiFi password need
  // someone who can reach Pipo: a tap on the head, once per connection.
  // Returns true while its screen is up.
  bool update_confirm(uint32_t now_ms);

  BoardConfig config_{};
  Preferences preferences_{};
  std::unique_ptr<DisplayBackend> display_;
  std::unique_ptr<MochiEyesEngine> eyes_;
  GestureService gesture_;
  BuzzerService buzzer_;
  ClockService clock_;
  ShuffleService shuffle_;
  PowerService power_;
  BatteryService battery_;
  MenuService menu_;
  BleService ble_;
  std::unique_ptr<CommandRouter> commands_;
  NotificationOverlay notif_;
  // BLE writes arrive on the NimBLE host task; they are queued here and run
  // on the main loop so the face engine is only touched from one task.
  std::mutex cmd_mutex_;
  std::deque<std::string> cmd_queue_;
  // Results from worker tasks (WiFi), run on the main loop the same way.
  std::deque<std::function<void()>> posted_;
  bool was_clock_enabled_ = false;
  std::string notified_face_;
  bool was_menu_open_ = false;
  bool trusted_ = false;          // tapped since the phone connected
  std::string confirm_cmd_;       // waits for the tap
  uint32_t confirm_since_ms_ = 0;
  bool confirming_ = false;
  bool ble_window_open_ = false;
  bool was_ble_connected_ = false;
  bool was_tilted_ = false;
  // A gesture reaction's face, and the face it replaced (to put back).
  std::string reaction_face_;
  std::string face_before_reaction_;
  bool reaction_over_ = false;
  uint32_t ble_window_started_ms_ = 0;
  uint32_t ble_window_duration_ms_ = 60000;
  uint32_t ble_window_deadline_ms_ = 0;
  uint32_t last_short_press_ms_ = 0;
  uint32_t sleep_timer_minutes_ = 0;
  // Settings the loop watches are re-read from NVS only after BLE commands
  // ran (the only way they change), not on every 33 ms tick.
  bool settings_dirty_ = true;
  bool sleep_requested_ = false;
  uint32_t sleep_requested_at_ms_ = 0;
  uint32_t ble_win_setting_ms_ = 0;
  uint32_t sleep_timer_setting_ = 0;
  uint32_t screen_off_minutes_ = 0;  // 0 = never
  bool screen_off_ = false;
  uint32_t sleep_timer_deadline_ms_ = 0;
  uint32_t last_activity_ms_ = 0;
  uint32_t last_app_command_ms_ = 0;
  uint32_t last_face_change_ms_ = 0;
  uint32_t frame_ms_ = 33;
  bool dimmed_ = false;
  HardwareStatus hw_{};
  WifiTimeSyncService wifi_{};
  static constexpr uint32_t kDoubleTapThresholdMs = 400;
};

} // namespace pipo
