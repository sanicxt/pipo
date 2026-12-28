#include "pipo/ble_service.hpp"

#include "esp_bt.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "host/ble_att.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "os/os_mbuf.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#include <algorithm>
#include <cstring>
#include <mutex>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

extern "C" void ble_store_config_init(void);

namespace pipo {

namespace {

static const char* kTag = "pipo_ble";
static BleService* s_service = nullptr;
static uint8_t s_own_addr_type = 0;
static uint16_t s_status_handle = 0;
static uint16_t s_gesture_handle = 0;
static uint16_t s_ota_control_handle = 0;
static uint16_t s_ota_data_handle = 0;
static uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static bool s_advertising = false;
// Advertise fast right after a tap or disconnect (quick to find), then slow
// down: at the 30-60 ms default the radio would wake ~20 times a second.
static bool s_adv_fast = true;
constexpr int32_t kFastAdvMs = 30000;
constexpr uint16_t kFastAdvItvlMin = 48;    // 30 ms (units of 0.625 ms)
constexpr uint16_t kFastAdvItvlMax = 96;    // 60 ms
constexpr uint16_t kSlowAdvItvlMin = 1636;  // ~1 s
constexpr uint16_t kSlowAdvItvlMax = 1700;
// Idle connection parameters are requested a moment after connecting, so
// service discovery runs at whatever the central picked.
constexpr int64_t kIdleParamsDelayUs = 2000000;
static int64_t s_conn_started_us = 0;
static bool s_idle_params_sent = false;
// Written by whoever notifies, read by the NimBLE host task on a GATT read.
static std::mutex s_value_mutex;
static std::string s_last_status = "ready";
static std::string s_last_gesture = "idle";

constexpr ble_uuid128_t kServiceUuid = BLE_UUID128_INIT(0x4b,0x91,0x31,0xc3,0xc9,0xc5,0xcc,0x8f,0x9e,0x45,0xb5,0x1f,0x01,0xc2,0xaf,0x4f);
constexpr ble_uuid128_t kCommandUuid = BLE_UUID128_INIT(0xa8,0x26,0x1b,0x36,0x07,0xea,0xf5,0xb7,0x88,0x46,0xe1,0x36,0x3e,0x48,0xb5,0xbe);
constexpr ble_uuid128_t kStatusUuid = BLE_UUID128_INIT(0x7e,0xe8,0x7b,0x5d,0x2e,0x7a,0x3d,0xbf,0x3a,0x41,0xf7,0xd8,0xe3,0xd5,0x95,0x1c);
constexpr ble_uuid128_t kGestureUuid = BLE_UUID128_INIT(0x3a,0x2f,0x1e,0x0d,0x9c,0x8b,0x7a,0x6f,0x5e,0x4d,0x3c,0x2b,0xa1,0xf0,0xe5,0xd1);
constexpr ble_uuid128_t kOtaServiceUuid = BLE_UUID128_INIT(0xd8,0xe6,0xfd,0x1d,0x4a,0x24,0xc6,0xb1,0x53,0x4c,0x4c,0x59,0x6d,0xd9,0xf1,0xd6);
constexpr ble_uuid128_t kOtaControlUuid = BLE_UUID128_INIT(0x30,0xd8,0xe3,0x3a,0x0e,0x27,0x22,0xb7,0xa4,0x46,0xc0,0x21,0xaa,0x71,0xd6,0x7a);
constexpr ble_uuid128_t kOtaDataUuid = BLE_UUID128_INIT(0xb0,0xa5,0xf8,0x45,0x8d,0xca,0x89,0x9b,0xd8,0x4c,0x40,0x1f,0x88,0x88,0x40,0x23);

void advertise();

int gap_event(struct ble_gap_event* event, void* arg) {
    switch (event->type) {
        case BLE_GAP_EVENT_CONNECT:
            if (event->connect.status == 0) {
                s_conn_handle = event->connect.conn_handle;
                s_advertising = false;
                s_conn_started_us = esp_timer_get_time();
                s_idle_params_sent = false;
                if (s_service) {
                    s_service->on_connected(s_conn_handle);
                    s_service->notify_status("connected");
                }
            } else {
                s_advertising = false;
                s_adv_fast = true;
                advertise();
            }
            return 0;
        case BLE_GAP_EVENT_DISCONNECT:
            s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
            s_advertising = false;
            s_adv_fast = true;
            if (s_service) s_service->on_disconnected();
            if (s_service && s_service->advertising_enabled()) {
                advertise();
            }
            return 0;
        case BLE_GAP_EVENT_ADV_COMPLETE:
            // The fast burst timed out (or advertising ended some other
            // way): carry on at the slow rate.
            s_advertising = false;
            s_adv_fast = false;
            if (s_service && s_service->advertising_enabled()) {
                advertise();
            }
            return 0;
        default:
            return 0;
    }
}

int gatt_access(uint16_t conn_handle, uint16_t attr_handle, struct ble_gatt_access_ctxt* ctxt, void* arg) {
    const ble_uuid_t* uuid = ctxt->chr->uuid;
    if (ble_uuid_cmp(uuid, &kCommandUuid.u) == 0 && ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
        std::string cmd;
        cmd.resize(OS_MBUF_PKTLEN(ctxt->om));
        os_mbuf_copydata(ctxt->om, 0, cmd.size(), cmd.data());
        if (s_service) {
            const std::string response = s_service->handle_command(cmd);
            if (!response.empty()) {
                s_service->notify_status(response);
            }
        }
        return 0;
    }

    if (ble_uuid_cmp(uuid, &kOtaControlUuid.u) == 0 && ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
        if (s_service && OS_MBUF_PKTLEN(ctxt->om) >= 1) {
            uint8_t opcode = 0;
            os_mbuf_copydata(ctxt->om, 0, 1, &opcode);
            s_service->ota_notify_control(s_service->ota_handle_control(opcode));
        }
        return 0;
    }

    if (ble_uuid_cmp(uuid, &kOtaDataUuid.u) == 0 && ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
        if (s_service) {
            // Only the NimBLE host task writes here, so one static buffer
            // saves a heap allocation per packet during an update.
            static uint8_t packet[BLE_ATT_ATTR_MAX_LEN];
            const size_t len = OS_MBUF_PKTLEN(ctxt->om);
            if (len > sizeof(packet)) {
                return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
            }
            if (len > 0) {
                os_mbuf_copydata(ctxt->om, 0, len, packet);
            }
            s_service->ota_notify_control(s_service->ota_handle_data(packet, len));
        }
        return 0;
    }

    const std::lock_guard<std::mutex> lock(s_value_mutex);
    const std::string* payload = nullptr;
    if (ble_uuid_cmp(uuid, &kStatusUuid.u) == 0) {
        payload = &s_last_status;
    } else if (ble_uuid_cmp(uuid, &kGestureUuid.u) == 0) {
        payload = &s_last_gesture;
    }
    if (payload) {
        os_mbuf_append(ctxt->om, payload->data(), payload->size());
    }
    return 0;
}

ble_gatt_chr_def kGattCharacteristics[] = {
    {&kCommandUuid.u, gatt_access, nullptr, nullptr, BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP, 0, nullptr, nullptr},
    {&kStatusUuid.u, gatt_access, nullptr, nullptr, BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY, 0, &s_status_handle, nullptr},
    {&kGestureUuid.u, gatt_access, nullptr, nullptr, BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY, 0, &s_gesture_handle, nullptr},
    {nullptr, nullptr, nullptr, nullptr, 0, 0, nullptr, nullptr},
};

ble_gatt_chr_def kOtaCharacteristics[] = {
    {&kOtaControlUuid.u, gatt_access, nullptr, nullptr, BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_NOTIFY, 0, &s_ota_control_handle, nullptr},
    {&kOtaDataUuid.u, gatt_access, nullptr, nullptr, BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP, 0, &s_ota_data_handle, nullptr},
    {nullptr, nullptr, nullptr, nullptr, 0, 0, nullptr, nullptr},
};

const struct ble_gatt_svc_def kGattServices[] = {
    {BLE_GATT_SVC_TYPE_PRIMARY, &kServiceUuid.u, nullptr, kGattCharacteristics},
    {BLE_GATT_SVC_TYPE_PRIMARY, &kOtaServiceUuid.u, nullptr, kOtaCharacteristics},
    {0, nullptr, nullptr, nullptr},
};

void on_reset(int reason) {
    ESP_LOGW(kTag, "nimble reset reason=%d", reason);
}

void on_sync(void) {
    ble_hs_id_infer_auto(0, &s_own_addr_type);
    if (s_service && s_service->advertising_enabled()) {
        advertise();
    }
}

void host_task(void* param) {
    nimble_port_run();
    nimble_port_freertos_deinit();
}

void advertise() {
    if (s_advertising) {
        return;
    }
    struct ble_hs_adv_fields adv_fields = {};
    adv_fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    adv_fields.uuids128 = const_cast<ble_uuid128_t*>(&kServiceUuid);
    adv_fields.num_uuids128 = 1;
    adv_fields.uuids128_is_complete = 1;
    int rc = ble_gap_adv_set_fields(&adv_fields);
    if (rc != 0) {
        ESP_LOGW(kTag, "adv fields set failed rc=%d", rc);
    }

    struct ble_hs_adv_fields rsp_fields = {};
    const char* name = ble_svc_gap_device_name();
    rsp_fields.name = reinterpret_cast<uint8_t*>(const_cast<char*>(name));
    rsp_fields.name_len = std::strlen(name);
    rsp_fields.name_is_complete = 1;
    rc = ble_gap_adv_rsp_set_fields(&rsp_fields);
    if (rc != 0) {
        // Fallback for long names: send a shortened scan response name.
        rsp_fields.name_len = std::min<uint8_t>(static_cast<uint8_t>(rsp_fields.name_len), 26U);
        rsp_fields.name_is_complete = 0;
        rc = ble_gap_adv_rsp_set_fields(&rsp_fields);
        if (rc != 0) {
            ESP_LOGW(kTag, "adv scan response set failed rc=%d", rc);
        }
    }

    struct ble_gap_adv_params adv = {};
    adv.conn_mode = BLE_GAP_CONN_MODE_UND;
    adv.disc_mode = BLE_GAP_DISC_MODE_GEN;
    adv.itvl_min = s_adv_fast ? kFastAdvItvlMin : kSlowAdvItvlMin;
    adv.itvl_max = s_adv_fast ? kFastAdvItvlMax : kSlowAdvItvlMax;
    rc = ble_gap_adv_start(s_own_addr_type, nullptr, s_adv_fast ? kFastAdvMs : BLE_HS_FOREVER, &adv,
                           gap_event, nullptr);
    if (rc != 0) {
        ESP_LOGW(kTag, "adv start failed rc=%d", rc);
        return;
    }
    s_advertising = true;
}

}  // namespace

esp_err_t BleService::start(const std::string& device_name, CommandHandler handler) {
    command_handler_ = std::move(handler);
    s_service = this;
    if (notify_mutex_ == nullptr) {
        notify_mutex_ = xSemaphoreCreateMutex();
    }
    ESP_ERROR_CHECK(nimble_port_init());
    // Below the +9 dBm default: plenty for a desk, less current on every
    // packet. On a battery 0 dBm (still a room's reach) keeps the radio's
    // bursts from browning out a weak cell.
    const esp_power_level_t level = low_power_radio_ ? ESP_PWR_LVL_N0 : ESP_PWR_LVL_P6;
    esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_DEFAULT, level);
    esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_ADV, level);
    esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_SCAN, level);
    ble_att_set_preferred_mtu(BLE_ATT_MTU_MAX);
    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.sync_cb = on_sync;
    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_gatts_count_cfg(kGattServices);
    ble_gatts_add_svcs(kGattServices);
    ble_svc_gap_device_name_set(device_name.c_str());
    ble_store_config_init();
    nimble_port_freertos_init(host_task);
    return ESP_OK;
}

void BleService::stop(bool disconnect_connected) {
    // Must stop BLE before deep sleep or ESP-IDF will panic & reboot.
    advertising_enabled_ = false;
    if (disconnect_connected && connected_ && s_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        ble_gap_terminate(s_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    }
    ble_gap_adv_stop();
    s_advertising = false;
}

void BleService::start_advertising() {
    advertising_enabled_ = true;
    if (s_advertising && !s_adv_fast) {
        // Asked to be found (tap, window opened): restart at the fast rate.
        ble_gap_adv_stop();
        s_advertising = false;
    }
    s_adv_fast = true;
    advertise();
}

bool BleService::advertising_enabled() const {
    return advertising_enabled_;
}

void BleService::poll() {
    if (ota_.poll()) {
        ota_notify_control(OtaService::kCtrlDoneNak);
        restore_connection_params();
    }
    if (connected_ && !s_idle_params_sent && !ota_.in_progress() &&
        esp_timer_get_time() - s_conn_started_us >= kIdleParamsDelayUs) {
        s_idle_params_sent = true;
        restore_connection_params();
    }
}

void BleService::notify_status(const std::string& status) {
    {
        const std::lock_guard<std::mutex> lock(s_value_mutex);
        s_last_status = status;
    }
    connected_ = s_conn_handle != BLE_HS_CONN_HANDLE_NONE;
    if (!connected_ || notify_mutex_ == nullptr) {
        return;
    }

    if (xSemaphoreTake(notify_mutex_, pdMS_TO_TICKS(100)) != pdTRUE) {
        return;
    }

    const uint16_t mtu = ble_att_mtu(s_conn_handle);
    const size_t max_payload = mtu > 3 ? static_cast<size_t>(mtu - 3) : 20U;
    // An attribute value is at most 512 bytes; Android drops longer notifications.
    const size_t chunk_size = std::clamp<size_t>(max_payload, 20U, 512U);

    if (status.size() <= chunk_size) {
        struct os_mbuf* om = ble_hs_mbuf_from_flat(status.data(), status.size());
        ble_gatts_notify_custom(s_conn_handle, s_status_handle, om);
        xSemaphoreGive(notify_mutex_);
        return;
    }

    for (size_t offset = 0; offset < status.size(); offset += chunk_size) {
        const size_t len = std::min(chunk_size, status.size() - offset);
        // Out of buffers just means the link is behind; giving up there would
        // leave the app with half a message.
        int rc = BLE_HS_ENOMEM;
        for (int attempt = 0; attempt < 20 && rc == BLE_HS_ENOMEM; ++attempt) {
            if (attempt > 0) vTaskDelay(pdMS_TO_TICKS(10));
            struct os_mbuf* om = ble_hs_mbuf_from_flat(status.data() + offset, len);
            if (om != nullptr) rc = ble_gatts_notify_custom(s_conn_handle, s_status_handle, om);
        }
        if (rc != 0) break;
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    xSemaphoreGive(notify_mutex_);
}

void BleService::notify_gesture(const std::string& gesture) {
    {
        const std::lock_guard<std::mutex> lock(s_value_mutex);
        s_last_gesture = gesture;
    }
    if (s_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        struct os_mbuf* om = ble_hs_mbuf_from_flat(gesture.data(), gesture.size());
        ble_gatts_notify_custom(s_conn_handle, s_gesture_handle, om);
    }
}

void BleService::on_connected(uint16_t conn_handle) {
    connected_ = conn_handle != BLE_HS_CONN_HANDLE_NONE;
    link_quiet_ = false;
}

void BleService::on_disconnected() {
    connected_ = false;
    ota_waiting_ = false;
    if (ota_.in_progress() && !ota_.reboot_pending()) {
        ota_.set_error("BLE Disconnected");
    }
}

void BleService::set_fast_connection_params() {
    if (s_conn_handle == BLE_HS_CONN_HANDLE_NONE) return;
    struct ble_gap_upd_params params = {};
    params.itvl_min = 6;
    params.itvl_max = 12;
    params.latency = 0;
    params.supervision_timeout = 180;
    ble_gap_update_params(s_conn_handle, &params);
}

void BleService::restore_connection_params() {
    if (s_conn_handle == BLE_HS_CONN_HANDLE_NONE) return;
    struct ble_gap_upd_params params = {};
    // 30-50 ms, and the peripheral may skip up to 3 events when it has
    // nothing to send, so an idle link wakes the radio ~4x less. Writes from
    // the app can wait up to ~200 ms. Timeout 4 s > 2 x (1 + latency) x interval.
    params.itvl_min = 24;
    params.itvl_max = 40;
    params.latency = 3;
    params.supervision_timeout = 400;
    ble_gap_update_params(s_conn_handle, &params);
}

void BleService::set_link_quiet(bool quiet) {
    if (quiet == link_quiet_ || !connected_ || !s_idle_params_sent || ota_.in_progress()) return;
    link_quiet_ = quiet;
    if (!quiet) {
        restore_connection_params();
        return;
    }
    if (s_conn_handle == BLE_HS_CONN_HANDLE_NONE) return;
    struct ble_gap_upd_params params = {};
    // 90-120 ms and up to 4 skipped events: the radio wakes about every
    // half second. A write from the app then waits up to ~0.6 s, and the
    // first command switches back to the normal link.
    // Timeout 6 s > 2 x (1 + latency) x interval.
    params.itvl_min = 72;
    params.itvl_max = 96;
    params.latency = 4;
    params.supervision_timeout = 600;
    ble_gap_update_params(s_conn_handle, &params);
}

void BleService::answer_ota(bool allow) {
    if (!ota_waiting_.exchange(false)) return;
    if (allow) {
        ota_gate_ = false;
        ota_notify_control(ota_handle_control(OtaService::kCtrlRequest));
    } else {
        ota_notify_control(OtaService::kCtrlRequestNak);
    }
}

uint8_t BleService::ota_handle_control(uint8_t opcode) {
    if (opcode == OtaService::kCtrlRequest && ota_gate_) {
        ota_waiting_ = true;
        return OtaService::kCtrlNop;
    }
    const uint8_t code = ota_.handle_control_write(opcode);
    if (code == OtaService::kCtrlRequestAck) {
        set_fast_connection_params();
    } else if (code == OtaService::kCtrlDoneAck || code == OtaService::kCtrlDoneNak) {
        restore_connection_params();
    }
    return code;
}

uint8_t BleService::ota_handle_data(const uint8_t* data, size_t len) {
    return ota_.handle_data_write(data, len);
}

void BleService::ota_notify_control(uint8_t code) const {
    if (code == OtaService::kCtrlNop || s_ota_control_handle == 0) {
        return;
    }
    uint8_t buf[OtaService::kCreditSize] = {code};
    size_t len = 1;
    if (code == OtaService::kCtrlRequestAck) {
        uint8_t ack[OtaService::kAckSize];
        len = ota_.request_ack_payload(ack);
        std::copy(ack, ack + len, buf);
    } else if (code == OtaService::kCtrlCredit) {
        len = ota_.credit_payload(buf);
    }
    struct os_mbuf* om = ble_hs_mbuf_from_flat(buf, len);
    if (om != nullptr) {
        ble_gatts_notify_custom(s_conn_handle, s_ota_control_handle, om);
    }
}

std::string BleService::handle_command(const std::string& command) const {
    return command_handler_ ? command_handler_(command) : std::string();
}

}  // namespace pipo
