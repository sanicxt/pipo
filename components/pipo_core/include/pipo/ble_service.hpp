#pragma once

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
    void stop(bool disconnect_connected = true);
    void start_advertising();
    bool advertising_enabled() const;
    void poll();
    void notify_status(const std::string& status);
    void notify_gesture(const std::string& gesture);
    std::string handle_command(const std::string& command) const;
    uint8_t ota_handle_control(uint8_t opcode);
    uint8_t ota_handle_data(const uint8_t* data, size_t len);
    bool ota_has_pending_notify() const;
    uint8_t ota_pending_notify_code() const;
    void ota_consume_pending_notify();
    void on_connected(uint16_t conn_handle);
    void on_disconnected();
    void set_fast_connection_params();
    void restore_connection_params();
    bool connected() const { return connected_; }
    OtaService& ota() { return ota_; }
    const OtaService& ota() const { return ota_; }

  private:
    CommandHandler command_handler_;
    OtaService ota_{};
    bool connected_ = false;
    // Advertising is off by default; the app decides when to advertise
    // (touch present: on touch, for the BLE window; touch absent: continuously).
    bool advertising_enabled_ = false;
    SemaphoreHandle_t notify_mutex_ = nullptr;
};

}  // namespace pipo
