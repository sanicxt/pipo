#pragma once

#include <atomic>
#include <cstdint>
#include <cstddef>
#include <functional>
#include <string>

#include "esp_err.h"
#include "pipo/ota_service.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

namespace pipo {

class BleService {
  public:
    using CommandHandler = std::function<std::string(const std::string&)>;

    esp_err_t start(const std::string& device_name, CommandHandler handler);
    // Before start(): transmit at 0 dBm instead of +6 (battery boards).
    void set_low_power_radio(bool on) { low_power_radio_ = on; }
    void stop(bool disconnect_connected = true);
    void start_advertising();
    bool advertising_enabled() const;
    void poll();
    void notify_status(const std::string& status);
    void notify_gesture(const std::string& gesture);
    std::string handle_command(const std::string& command) const;
    uint8_t ota_handle_control(uint8_t opcode);
    uint8_t ota_handle_data(const uint8_t* data, size_t len);
    // Notifies an OTA control code, with its payload for acks and credits.
    void ota_notify_control(uint8_t code) const;
    // With the gate on, an update request waits until the main loop answers
    // it: a tap on the head allows it, and the rest of that connection.
    void set_ota_gate(bool on) { ota_gate_ = on; }
    bool ota_waiting() const { return ota_waiting_; }
    void answer_ota(bool allow);
    void on_connected(uint16_t conn_handle);
    void on_disconnected();
    void set_fast_connection_params();
    void restore_connection_params();
    // Battery saving while the app is open but idle: a slower link with more
    // skipped events. Ignored during OTA and before the link has settled.
    void set_link_quiet(bool quiet);
    bool connected() const { return connected_; }
    OtaService& ota() { return ota_; }
    const OtaService& ota() const { return ota_; }

  private:
    CommandHandler command_handler_;
    bool low_power_radio_ = false;
    bool link_quiet_ = false;
    OtaService ota_{};
    std::atomic<bool> ota_gate_{false};
    std::atomic<bool> ota_waiting_{false};
    bool connected_ = false;
    // Advertising is off by default; the app decides when to advertise
    // (touch present: on touch, for the BLE window; touch absent: continuously).
    bool advertising_enabled_ = false;
    SemaphoreHandle_t notify_mutex_ = nullptr;
};

}  // namespace pipo
