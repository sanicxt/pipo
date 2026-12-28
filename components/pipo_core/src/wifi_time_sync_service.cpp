#include "pipo/wifi_time_sync_service.hpp"

#include <algorithm>
#include <cstring>
#include <ctime>
#include <memory>
#include <sys/time.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_coexist.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pipo/preferences.hpp"

namespace pipo {

namespace {
constexpr char kTag[] = "pipo_wifi";
constexpr uint32_t kSyncTaskStack = 4096;
constexpr uint16_t kMaxScanAps = 20;
constexpr int8_t kWifiTxPowerQdbm = 34;  // 0.25 dBm units: 8.5 dBm

volatile bool s_sta_started = false;
volatile bool s_got_ip = false;
volatile int s_disconnect_reason = 0;
static bool s_wifi_infra_inited = false;

void wifi_event_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
  if (event_base == WIFI_EVENT) {
    switch (event_id) {
      case WIFI_EVENT_STA_START:
        s_sta_started = true;
        break;
      case WIFI_EVENT_STA_DISCONNECTED: {
        const auto* d = static_cast<wifi_event_sta_disconnected_t*>(event_data);
        s_disconnect_reason = d ? d->reason : -1;
        break;
      }
      default:
        break;
    }
  } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
    s_got_ip = true;
  }
}
}  // namespace

struct WifiTimeSyncService::SyncContext {
  WifiTimeSyncService* self;
  std::function<void(const std::string&)> on_done;
  std::function<void()> pre_sync;
};

struct WifiTimeSyncService::ScanContext {
  WifiTimeSyncService* self;
  std::function<void(const std::vector<WifiApInfo>&)> on_done;
};

void WifiTimeSyncService::sync_task(void* arg) {
  {
    std::unique_ptr<SyncContext> ctx(static_cast<SyncContext*>(arg));
    WifiTimeSyncService* self = ctx->self;
    // Checked before pre_sync stops BLE, so a refused sync keeps the link.
    const bool powered = self->power_ok();
    if (powered && ctx->pre_sync) {
      vTaskDelay(pdMS_TO_TICKS(200));  // lets the "started" reply reach the app
      auto done = std::make_shared<std::atomic<bool>>(false);
      self->post_([pre = ctx->pre_sync, done]() {
        pre();
        *done = true;
      });
      for (int i = 0; i < 100 && !*done; ++i) vTaskDelay(pdMS_TO_TICKS(10));
    }
    const bool ok = powered && self->sync_claimed(20000);
    const std::string result = ok        ? "wifi sync ok"
                               : powered ? "wifi sync failed: " + self->last_status()
                                         : std::string("wifi sync failed: battery too low for wifi");
    self->busy_ = false;
    self->post_([self, ok, result, on_done = ctx->on_done]() {
      if (ok) self->report_time();
      if (on_done) on_done(result);
    });
  }  // vTaskDelete never returns, so destructors must have run by now
  vTaskDelete(nullptr);
}

void WifiTimeSyncService::scan_task(void* arg) {
  {
    std::unique_ptr<ScanContext> ctx(static_cast<ScanContext*>(arg));
    std::vector<WifiApInfo> aps;
    ctx->self->scan_claimed(aps);
    ctx->self->busy_ = false;
    ctx->self->post_([aps = std::move(aps), on_done = ctx->on_done]() {
      if (on_done) on_done(aps);
    });
  }  // vTaskDelete never returns, so destructors must have run by now
  vTaskDelete(nullptr);
}

bool WifiTimeSyncService::begin() {
  bool idle = false;
  return busy_.compare_exchange_strong(idle, true);
}

void WifiTimeSyncService::set_status(const char* status) {
  const std::lock_guard<std::mutex> lock(mutex_);
  last_status_ = status;
}

// SNTP has set the system clock by now; this passes it on to the clock.
void WifiTimeSyncService::report_time() {
  struct timeval tv {};
  gettimeofday(&tv, nullptr);
  if (on_time_) on_time_(static_cast<uint64_t>(tv.tv_sec) * 1000ULL + static_cast<uint64_t>(tv.tv_usec / 1000));
}

void WifiTimeSyncService::init(Preferences& prefs) {
  prefs_ = &prefs;
  ssid_ = prefs.getString("wifi_ssid", "");
  pass_ = prefs.getString("wifi_pass", "");
}

bool WifiTimeSyncService::configured() const {
  return !ssid().empty();
}

void WifiTimeSyncService::set_ssid(const std::string& ssid) {
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    ssid_ = ssid;
  }
  if (prefs_) prefs_->putString("wifi_ssid", ssid.c_str());
}

void WifiTimeSyncService::set_pass(const std::string& pass) {
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    pass_ = pass;
  }
  if (prefs_) prefs_->putString("wifi_pass", pass.c_str());
}

std::string WifiTimeSyncService::ssid() const {
  const std::lock_guard<std::mutex> lock(mutex_);
  return ssid_;
}
std::string WifiTimeSyncService::pass() const {
  const std::lock_guard<std::mutex> lock(mutex_);
  return pass_;
}
std::string WifiTimeSyncService::last_status() const {
  const std::lock_guard<std::mutex> lock(mutex_);
  return last_status_;
}

void WifiTimeSyncService::set_time_callback(std::function<void(uint64_t)> cb) {
  on_time_ = std::move(cb);
}

bool WifiTimeSyncService::bring_up() {
  s_sta_started = false;
  s_got_ip = false;
  s_disconnect_reason = 0;

  if (!power_ok()) {
    set_status("battery too low for wifi");
    return false;
  }

  // Light sleep (CONFIG_PM_ENABLE) stalls the wifi task mid-start while the
  // station is in the disconnected state, so STA_START never fires.
  esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "wifi_sync", &pm_lock_);
  if (pm_lock_) esp_pm_lock_acquire(pm_lock_);

  if (!s_wifi_infra_inited) {
    esp_netif_init();
    esp_event_loop_create_default();
    s_wifi_infra_inited = true;
  }
  netif_ = esp_netif_create_default_wifi_sta();

  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  const esp_err_t init_rc = esp_wifi_init(&cfg);
  if (init_rc != ESP_OK) {
    set_status("wifi init failed");
    if (netif_) {
      esp_netif_destroy_default_wifi(netif_);
      netif_ = nullptr;
    }
    if (pm_lock_) {
      esp_pm_lock_release(pm_lock_);
      esp_pm_lock_delete(pm_lock_);
      pm_lock_ = nullptr;
    }
    return false;
  }

  // Our own NVS keys hold the credentials; the driver's copy would only be
  // another flash write on every sync and scan.
  esp_wifi_set_storage(WIFI_STORAGE_RAM);
  esp_wifi_set_mode(WIFI_MODE_STA);
  wifi_config_t wc = {};
  // Both fields may be full length without a terminator.
  const std::string ssid_now = ssid(), pass_now = pass();
  std::memcpy(wc.sta.ssid, ssid_now.data(), std::min(ssid_now.size(), sizeof(wc.sta.ssid)));
  std::memcpy(wc.sta.password, pass_now.data(), std::min(pass_now.size(), sizeof(wc.sta.password)));
  wc.sta.pmf_cfg.capable = true;
  esp_wifi_set_config(WIFI_IF_STA, &wc);
  if (esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, nullptr) != ESP_OK) {
    ESP_LOGW(kTag, "failed to register WIFI_EVENT handler");
  }
  if (esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, nullptr) != ESP_OK) {
    ESP_LOGW(kTag, "failed to register IP_EVENT handler");
  }
  if (esp_wifi_start() != ESP_OK) {
    set_status("wifi start failed");
    esp_wifi_deinit();
    if (netif_) {
      esp_netif_destroy_default_wifi(netif_);
      netif_ = nullptr;
    }
    if (pm_lock_) {
      esp_pm_lock_release(pm_lock_);
      esp_pm_lock_delete(pm_lock_);
      pm_lock_ = nullptr;
    }
    return false;
  }

  // WiFi TX at the default 20 dBm draws 300+ mA bursts, more than a LiPo
  // through the board's small 3.3 V regulator holds up: the rail sags under
  // the brownout level and the chip resets, sooner as the cell runs down.
  // 8.5 dBm still reaches a home router with a much lower peak.
  // Set after esp_wifi_start (it is ignored before), ahead of any scan or
  // connect, the first frames sent.
  esp_wifi_set_max_tx_power(kWifiTxPowerQdbm);

  // esp_coex_preference_set is deprecated since IDF v6.0, but the replacement
  // esp_coex_status_bit_set/clear only expose BLE/BT status bits (no WIFI
  // equivalent), so there is no non-deprecated way to prefer wifi here.
  esp_coex_preference_set(ESP_COEX_PREFER_WIFI);

  const uint32_t start_deadline = static_cast<uint32_t>(esp_timer_get_time() / 1000ULL) + 3000;
  while (!s_sta_started && static_cast<uint32_t>(esp_timer_get_time() / 1000ULL) < start_deadline) {
    vTaskDelay(pdMS_TO_TICKS(20));
  }
  return true;
}

void WifiTimeSyncService::bring_down() {
  esp_event_handler_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler);
  esp_event_handler_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler);
  esp_wifi_stop();
  esp_wifi_deinit();
  if (netif_) {
    esp_netif_destroy_default_wifi(netif_);
    netif_ = nullptr;
  }
  if (pm_lock_) {
    esp_pm_lock_release(pm_lock_);
    esp_pm_lock_delete(pm_lock_);
    pm_lock_ = nullptr;
  }
}

bool WifiTimeSyncService::sync_locked(uint32_t timeout_ms) {
  const uint32_t deadline = static_cast<uint32_t>(esp_timer_get_time() / 1000ULL) + timeout_ms;
  bool got_ip = false;

  for (int attempt = 0; attempt < 5 && !got_ip; ++attempt) {
    s_disconnect_reason = 0;
    s_got_ip = false;
    const esp_err_t connect_rc = esp_wifi_connect();
    if (connect_rc != ESP_OK) {
      vTaskDelay(pdMS_TO_TICKS(500));
      continue;
    }
    const uint32_t attempt_deadline = std::min(
        static_cast<uint32_t>(esp_timer_get_time() / 1000ULL) + 6000, deadline);
    while (static_cast<uint32_t>(esp_timer_get_time() / 1000ULL) < attempt_deadline) {
      if (s_got_ip) {
        got_ip = true;
        break;
      }
      if (s_disconnect_reason != 0) break;
      vTaskDelay(pdMS_TO_TICKS(50));
    }
    if (got_ip) break;
    if (static_cast<uint32_t>(esp_timer_get_time() / 1000ULL) >= deadline) break;
    vTaskDelay(pdMS_TO_TICKS(500));
  }
  if (!got_ip) {
    set_status("wifi connect timeout");
    return false;
  }

  const uint32_t now_ms = static_cast<uint32_t>(esp_timer_get_time() / 1000ULL);
  const uint32_t remaining = (deadline > now_ms) ? (deadline - now_ms) : 1000;

  esp_sntp_config_t sntp_config = ESP_NETIF_SNTP_DEFAULT_CONFIG("time.google.com");
  const esp_err_t sntp_rc = esp_netif_sntp_init(&sntp_config);
  if (sntp_rc != ESP_OK) {
    set_status("sntp init failed");
    return false;
  }
  const esp_err_t wait_rc = esp_netif_sntp_sync_wait(pdMS_TO_TICKS(remaining));
  bool synced = (wait_rc == ESP_OK);
  esp_netif_sntp_deinit();

  if (synced) {
    time_t now = 0;
    time(&now);
    if (now > 1000000000) {
      set_status("synced");
    } else {
      synced = false;
      set_status("sntp time invalid");
    }
  } else {
    set_status("sntp timeout");
  }

  return synced;
}

bool WifiTimeSyncService::sync_claimed(uint32_t timeout_ms) {
  if (!configured()) {
    set_status("no wifi configured");
    return false;
  }
  if (!bring_up()) return false;
  const bool ok = sync_locked(timeout_ms);
  bring_down();
  return ok;
}

bool WifiTimeSyncService::scan_claimed(std::vector<WifiApInfo>& out) {
  if (!bring_up()) return false;

  wifi_scan_config_t scan_cfg = {};
  scan_cfg.show_hidden = true;
  scan_cfg.scan_type = WIFI_SCAN_TYPE_ACTIVE;
  const esp_err_t scan_rc = esp_wifi_scan_start(&scan_cfg, true);
  if (scan_rc == ESP_OK) {
    uint16_t ap_count = 0;
    esp_wifi_scan_get_ap_num(&ap_count);
    if (ap_count > kMaxScanAps) ap_count = kMaxScanAps;
    if (ap_count > 0) {
      auto* records = static_cast<wifi_ap_record_t*>(calloc(ap_count, sizeof(wifi_ap_record_t)));
      if (records) {
        esp_wifi_scan_get_ap_records(&ap_count, records);
        for (uint16_t i = 0; i < ap_count; ++i) {
          WifiApInfo info;
          info.ssid = reinterpret_cast<const char*>(records[i].ssid);
          info.rssi = records[i].rssi;
          info.authmode = records[i].authmode;
          out.push_back(info);
        }
        free(records);
      }
    }
  }
  set_status(scan_rc == ESP_OK ? "scan done" : "scan failed");
  bring_down();
  return scan_rc == ESP_OK;
}

bool WifiTimeSyncService::scan_async(std::function<void(const std::vector<WifiApInfo>&)> on_done) {
  if (!post_ || !begin()) return false;
  auto* ctx = new ScanContext{this, std::move(on_done)};
  if (xTaskCreate(scan_task, "wifi_scan", kSyncTaskStack, ctx, tskIDLE_PRIORITY + 1, nullptr) != pdPASS) {
    delete ctx;
    busy_ = false;
    return false;
  }
  return true;
}

bool WifiTimeSyncService::sync_async(std::function<void(const std::string&)> on_done,
                                     std::function<void()> pre_sync) {
  if (!post_ || !begin()) return false;
  auto* ctx = new SyncContext{this, std::move(on_done), std::move(pre_sync)};
  if (xTaskCreate(sync_task, "wifi_sync", kSyncTaskStack, ctx, tskIDLE_PRIORITY + 1, nullptr) != pdPASS) {
    delete ctx;
    busy_ = false;
    return false;
  }
  return true;
}

}  // namespace pipo
