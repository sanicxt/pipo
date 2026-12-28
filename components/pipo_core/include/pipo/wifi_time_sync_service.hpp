#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "esp_netif.h"
#include "esp_pm.h"

namespace pipo {

class Preferences;

struct WifiApInfo {
  std::string ssid;
  int rssi;
  int authmode;
};

class WifiTimeSyncService {
 public:
  void init(Preferences& prefs);
  bool configured() const;
  // Both calls do the radio work on their own task, but every callback
  // runs on the main loop, through the poster. False if WiFi is busy.
  using Poster = std::function<void(std::function<void()>)>;
  void set_poster(Poster post) { post_ = std::move(post); }
  bool sync_async(std::function<void(const std::string&)> on_done,
                  std::function<void()> pre_sync = nullptr);
  void set_ssid(const std::string& ssid);
  void set_pass(const std::string& pass);
  std::string ssid() const;
  std::string pass() const;
  std::string last_status() const;
  void set_time_callback(std::function<void(uint64_t epoch_ms)> cb);
  bool scan_async(std::function<void(const std::vector<WifiApInfo>&)> on_done);
  // Asked before the radio starts; false (battery too low) skips WiFi.
  void set_power_check(std::function<bool()> check) { power_ok_ = std::move(check); }
  bool power_ok() const { return !power_ok_ || power_ok_(); }

 private:
  struct SyncContext;
  struct ScanContext;
  static void sync_task(void* arg);
  static void scan_task(void* arg);
  bool begin();  // claims the radio; false if a sync or scan is running
  bool sync_claimed(uint32_t timeout_ms);
  bool scan_claimed(std::vector<WifiApInfo>& out);
  void report_time();
  void set_status(const char* status);
  bool bring_up();
  void bring_down();
  bool sync_locked(uint32_t timeout_ms);

  Preferences* prefs_ = nullptr;
  mutable std::mutex mutex_;  // the strings: read by the worker and the main loop
  std::string ssid_;
  std::string pass_;
  std::string last_status_;
  std::function<void(uint64_t)> on_time_;
  std::function<bool()> power_ok_;
  std::atomic<bool> busy_{false};
  Poster post_;
  esp_pm_lock_handle_t pm_lock_ = nullptr;
  esp_netif_t* netif_ = nullptr;
};

}  // namespace pipo
