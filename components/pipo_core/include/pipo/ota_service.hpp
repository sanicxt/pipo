#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>

#include "esp_err.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"

namespace pipo {

class OtaService {
  public:
    static constexpr uint8_t kCtrlNop = 0x00;
    static constexpr uint8_t kCtrlRequest = 0x01;
    static constexpr uint8_t kCtrlRequestAck = 0x02;
    static constexpr uint8_t kCtrlRequestNak = 0x03;
    static constexpr uint8_t kCtrlDone = 0x04;
    static constexpr uint8_t kCtrlDoneAck = 0x05;
    static constexpr uint8_t kCtrlDoneNak = 0x06;
    static constexpr uint8_t kCtrlCredit = 0x07;

    // Streaming (protocol 2). The request ack is {kCtrlRequestAck,
    // kStreamProtocol, kCreditBatch, kStreamWindow}: the app may then write
    // without response, keeping at most kStreamWindow packets beyond the
    // last credit. A credit is {kCtrlCredit, packets written, u32 LE},
    // cumulative so a lost one cannot stall the app. Older apps read only
    // the first byte and keep writing with response.
    // The window stays small because esp_nimble_hci drops an incoming ACL
    // packet after ~30 ms without a free host buffer, and the host task is
    // busy in esp_ota_write (sector erases) while packets arrive. A credit
    // every 8 full packets is about one 4 KB flash sector.
    static constexpr uint8_t kStreamProtocol = 2;
    static constexpr uint8_t kCreditBatch = 8;
    static constexpr uint8_t kStreamWindow = 16;
    static constexpr size_t kAckSize = 4;
    static constexpr size_t kCreditSize = 5;
    size_t request_ack_payload(uint8_t (&out)[kAckSize]) const;
    size_t credit_payload(uint8_t (&out)[kCreditSize]) const;

    bool in_progress() const { return in_progress_; }
    bool reboot_pending() const { return reboot_pending_; }
    bool error_pending() const;
    const char* error_message() const { return error_message_; }
    void set_error(const char* msg);
    int progress_percent() const;
    uint32_t bytes_received() const { return bytes_rx_; }
    uint32_t expected_size() const { return transfer_size_hint_ > 0 ? transfer_size_hint_ : expected_size_; }
    uint32_t packets_received() const { return packets_rx_; }
    uint16_t packet_size() const { return packet_size_; }
    bool progress_known() const { return transfer_size_hint_ > 0; }

    void reset();
    esp_err_t set_packet_size(uint16_t packet_size);
    uint8_t handle_control_write(uint8_t opcode);
    uint8_t handle_data_write(const uint8_t* data, size_t len);
    // Main loop: reboots after an update, and gives up on one whose data
    // stopped coming (true once then, so the app can be told).
    bool poll();

  private:
    static constexpr int64_t kStallUs = 30000000;
    // Writes arrive on the NimBLE host task, the stall check runs on the main
    // loop; recursive because the handlers end in set_error() and reset().
    std::recursive_mutex mutex_;
    int64_t last_rx_us_ = 0;
    bool in_progress_ = false;
    bool reboot_pending_ = false;
    uint16_t packet_size_ = 0;
    uint32_t packets_rx_ = 0;
    uint32_t bytes_rx_ = 0;
    uint32_t expected_size_ = 0;
    uint32_t transfer_size_hint_ = 0;
    uint64_t reboot_at_us_ = 0;
    uint64_t show_error_until_us_ = 0;
    const char* error_message_ = nullptr;
    const esp_partition_t* ota_partition_ = nullptr;
    esp_ota_handle_t ota_handle_ = 0;
};

}  // namespace pipo
