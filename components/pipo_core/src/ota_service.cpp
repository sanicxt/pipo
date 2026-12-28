#include "pipo/ota_service.hpp"

#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "esp_system.h"

namespace pipo {

namespace {

static const char* kTag = "pipo_ota";
static constexpr uint8_t kMetaMagic0 = 0x4c; // 'L'
static constexpr uint8_t kMetaMagic1 = 0x52; // 'R'

}  // namespace

void OtaService::reset() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (ota_handle_ != 0) {
        esp_ota_abort(ota_handle_);
    }
    in_progress_ = false;
    reboot_pending_ = false;
    packet_size_ = 0;
    packets_rx_ = 0;
    bytes_rx_ = 0;
    expected_size_ = 0;
    transfer_size_hint_ = 0;
    reboot_at_us_ = 0;
    ota_partition_ = nullptr;
    ota_handle_ = 0;
}

esp_err_t OtaService::set_packet_size(uint16_t packet_size) {
    packet_size_ = packet_size;
    return ESP_OK;
}

uint8_t OtaService::handle_control_write(uint8_t opcode) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    last_rx_us_ = esp_timer_get_time();
    if (opcode == kCtrlRequest) {
        if (in_progress_) {
            reset();
        }
        ota_partition_ = esp_ota_get_next_update_partition(nullptr);
        if (ota_partition_ == nullptr) {
            ESP_LOGW(kTag, "no OTA partition available");
            return kCtrlRequestNak;
        }
        const esp_err_t err = esp_ota_begin(ota_partition_, OTA_WITH_SEQUENTIAL_WRITES, &ota_handle_);
        if (err != ESP_OK) {
            ESP_LOGW(kTag, "esp_ota_begin failed: %s", esp_err_to_name(err));
            set_error("Begin error");
            return kCtrlRequestNak;
        }
        in_progress_ = true;
        packets_rx_ = 0;
        bytes_rx_ = 0;
        expected_size_ = ota_partition_->size;
        ESP_LOGI(kTag, "OTA started, pkt=%u", static_cast<unsigned>(packet_size_));
        return kCtrlRequestAck;
    }

    if (opcode == kCtrlDone) {
        if (!in_progress_) {
            return kCtrlDoneNak;
        }

        // Packets written without response can be lost on the phone or in
        // a full host queue; a short image would otherwise only show up
        // as a failed hash.
        if (transfer_size_hint_ > 0 && bytes_rx_ != transfer_size_hint_) {
            ESP_LOGW(kTag, "OTA size mismatch: rx=%u, expected=%u",
                     (unsigned)bytes_rx_, (unsigned)transfer_size_hint_);
            set_error("Missing data!");
            return kCtrlDoneNak;
        }

        const esp_err_t end_err = esp_ota_end(ota_handle_);
        ota_handle_ = 0;
        if (end_err != ESP_OK) {
            ESP_LOGW(kTag, "esp_ota_end failed: %s", esp_err_to_name(end_err));
            set_error(end_err == ESP_ERR_OTA_VALIDATE_FAILED ? "Bad image!" : "End error");
            return kCtrlDoneNak;
        }

        const esp_err_t boot_err = esp_ota_set_boot_partition(ota_partition_);
        if (boot_err != ESP_OK) {
            ESP_LOGW(kTag, "set_boot_partition failed: %s", esp_err_to_name(boot_err));
            set_error("Boot set error");
            return kCtrlDoneNak;
        }

        in_progress_ = false;
        reboot_pending_ = true;
        reboot_at_us_ = esp_timer_get_time() + 1000000ULL;
        ESP_LOGI(kTag, "OTA complete, rebooting soon");
        return kCtrlDoneAck;
    }

    return kCtrlNop;
}

uint8_t OtaService::handle_data_write(const uint8_t* data, size_t len) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (data == nullptr || len == 0) {
        return kCtrlNop;
    }

    if (!in_progress_ && len == 2) {
        packet_size_ = static_cast<uint16_t>(data[0]) | (static_cast<uint16_t>(data[1]) << 8);
        return kCtrlNop;
    }

    if (!in_progress_ && len == 8 && data[0] == kMetaMagic0 && data[1] == kMetaMagic1) {
        packet_size_ = static_cast<uint16_t>(data[2]) | (static_cast<uint16_t>(data[3]) << 8);
        transfer_size_hint_ = static_cast<uint32_t>(data[4]) |
                              (static_cast<uint32_t>(data[5]) << 8) |
                              (static_cast<uint32_t>(data[6]) << 16) |
                              (static_cast<uint32_t>(data[7]) << 24);
        return kCtrlNop;
    }

    if (!in_progress_) {
        return kCtrlDoneNak;
    }

    if (packets_rx_ == 0 && (data[0] != 0xE9 || len < 16)) {
        ESP_LOGW(kTag, "invalid image header: 0x%02x, len=%zu", data[0], len);
        set_error("Invalid ESP32 bin!");
        return kCtrlDoneNak;
    }

    if (ota_partition_ != nullptr && bytes_rx_ + len > ota_partition_->size) {
        ESP_LOGW(kTag, "OTA data exceeds partition size! rx=%u, len=%zu, max=%u",
                 (unsigned)bytes_rx_, len, (unsigned)ota_partition_->size);
        set_error("File too large!");
        return kCtrlDoneNak;
    }

    // Every packet but the last is full size, so a shorter one was cut by
    // the sender (an over-MTU write without response) and the image is lost.
    const bool last = transfer_size_hint_ > 0 && bytes_rx_ + len == transfer_size_hint_;
    if (packet_size_ > 0 && transfer_size_hint_ > 0 && len != packet_size_ && !last) {
        ESP_LOGW(kTag, "OTA packet %u is %zu bytes, expected %u",
                 (unsigned)packets_rx_, len, (unsigned)packet_size_);
        set_error("Bad packet size!");
        return kCtrlDoneNak;
    }

    const esp_err_t err = esp_ota_write(ota_handle_, data, len);
    if (err != ESP_OK) {
        ESP_LOGW(kTag, "esp_ota_write failed: %s", esp_err_to_name(err));
        set_error("Write error!");
        return kCtrlDoneNak;
    }

    last_rx_us_ = esp_timer_get_time();
    packets_rx_++;
    bytes_rx_ += static_cast<uint32_t>(len);

    // Written to flash, so the app may send another batch.
    return (packets_rx_ % kCreditBatch) == 0 ? kCtrlCredit : kCtrlNop;
}

size_t OtaService::request_ack_payload(uint8_t (&out)[kAckSize]) const {
    out[0] = kCtrlRequestAck;
    out[1] = kStreamProtocol;
    out[2] = kCreditBatch;
    out[3] = kStreamWindow;
    return kAckSize;
}

size_t OtaService::credit_payload(uint8_t (&out)[kCreditSize]) const {
    out[0] = kCtrlCredit;
    out[1] = static_cast<uint8_t>(packets_rx_);
    out[2] = static_cast<uint8_t>(packets_rx_ >> 8);
    out[3] = static_cast<uint8_t>(packets_rx_ >> 16);
    out[4] = static_cast<uint8_t>(packets_rx_ >> 24);
    return kCreditSize;
}

bool OtaService::poll() {
    if (reboot_pending_ && esp_timer_get_time() >= static_cast<int64_t>(reboot_at_us_)) {
        esp_restart();
    }
    if (!in_progress_) return false;
    // A write in flight holds the lock for its flash erase; that is
    // progress, so look again next frame.
    std::unique_lock<std::recursive_mutex> lock(mutex_, std::try_to_lock);
    if (!lock.owns_lock() || !in_progress_ || esp_timer_get_time() - last_rx_us_ < kStallUs) return false;
    ESP_LOGW(kTag, "no OTA data for %d s, giving up", static_cast<int>(kStallUs / 1000000));
    set_error("Update stalled");
    return true;
}

int OtaService::progress_percent() const {
    if (bytes_rx_ == 0 || !in_progress_) {
        return 0;
    }
    uint32_t estimated_total = transfer_size_hint_ > 0 ? transfer_size_hint_ : expected_size_;
    if (estimated_total == 0) {
        return 0;
    }
    int pct = static_cast<int>((static_cast<uint64_t>(bytes_rx_) * 100) / estimated_total);
    if (pct > 99 && in_progress_) {
        pct = 99;
    }
    return pct;
}

bool OtaService::error_pending() const {
    return show_error_until_us_ > 0 && esp_timer_get_time() < show_error_until_us_;
}

void OtaService::set_error(const char* msg) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    error_message_ = msg;
    show_error_until_us_ = esp_timer_get_time() + 3000000ULL;
    reset();
}

}  // namespace pipo
