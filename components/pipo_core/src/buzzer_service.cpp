#include "pipo/buzzer_service.hpp"
#include "pipo/musical_score_encoder.h"

#include "driver/gpio.h"
#include "driver/rmt_tx.h"
#include "esp_log.h"
#include "esp_rom_gpio.h"

namespace pipo {

static const char* kTag = "pipo_buzzer";
static constexpr uint32_t kRes = 1000000;

static const BuzzerService::Note kToggleOn[]  = {{2800, 60}};
static const BuzzerService::Note kToggleOff[] = {{1800, 60}};
static const BuzzerService::Note kPowerOn[]   = {{2800, 70}, {3500, 70}, {4200, 100}};
static const BuzzerService::Note kPowerOff[]  = {{2800, 100}, {1800, 150}};

// Ode to Joy — Beethoven (Symphony No. 9)
// Tempo: quarter note ≈ 300ms, half note ≈ 600ms
static constexpr uint32_t Q = 300;  // quarter note
static constexpr uint32_t H = 600;  // half note
static constexpr uint32_t C4 = 262;
static constexpr uint32_t D4 = 294;
static constexpr uint32_t E4 = 330;
static constexpr uint32_t F4 = 349;
static constexpr uint32_t G4 = 392;

static const BuzzerService::Note kOdeToJoy[] = {
    {E4, Q}, {E4, Q}, {F4, Q}, {G4, Q}, {G4, Q}, {F4, Q}, {E4, Q}, {D4, Q},
    {C4, Q}, {C4, Q}, {D4, Q}, {E4, Q}, {E4, H}, {D4, Q}, {D4, H},
    {E4, Q}, {E4, Q}, {F4, Q}, {G4, Q}, {G4, Q}, {F4, Q}, {E4, Q}, {D4, Q},
    {C4, Q}, {C4, Q}, {D4, Q}, {E4, Q}, {D4, H}, {C4, Q}, {C4, H},
};

void BuzzerService::init(int pin) {
    if (pin < 0) { ESP_LOGW(kTag, "no pin, disabled"); return; }
    pin_ = pin;

    gpio_num_t g = static_cast<gpio_num_t>(pin_);
    esp_rom_gpio_pad_select_gpio(g);
    gpio_set_drive_capability(g, GPIO_DRIVE_CAP_3);

    rmt_tx_channel_config_t tx = {};
    tx.clk_src = RMT_CLK_SRC_DEFAULT;
    tx.gpio_num = g;
    tx.mem_block_symbols = 64;
    tx.resolution_hz = kRes;
    tx.trans_queue_depth = 10;

    rmt_channel_handle_t ch = nullptr;
    ESP_ERROR_CHECK(rmt_new_tx_channel(&tx, &ch));
    chan_ = ch;

    musical_score_encoder_config_t ec = {.resolution = kRes};
    rmt_encoder_handle_t enc = nullptr;
    ESP_ERROR_CHECK(rmt_new_musical_score_encoder(&ec, &enc));
    encoder_ = enc;

    ESP_ERROR_CHECK(rmt_enable(ch));
    lock_ = xSemaphoreCreateMutex();
    initialized_ = lock_ != nullptr;
    ESP_LOGI(kTag, "buzzer GPIO%d (RMT, 40mA drive)", pin_);
}

void BuzzerService::play_seq(const Note* notes, int count) {
    if (!initialized_ || count < 1) return;
    xSemaphoreTake(lock_, portMAX_DELAY);
    auto* ch  = static_cast<rmt_channel_handle_t>(chan_);
    auto* enc = static_cast<rmt_encoder_handle_t>(encoder_);
    rmt_encoder_reset(enc);

    for (int i = 0; i < count && !cancel_.load(); ++i) {
        const Note& n = notes[i];
        if (n.freq_hz == 0) {
            vTaskDelay(pdMS_TO_TICKS(n.duration_ms));
            continue;
        }
        rmt_transmit_config_t tc = {};
        const uint32_t cycles = n.duration_ms * n.freq_hz / 1000;
        tc.loop_count = cycles > 0 ? static_cast<int>(cycles) : 1;
        // &n points into a static table, so it outlives the transfer.
        const esp_err_t err = rmt_transmit(ch, enc, &n, sizeof(n), &tc);
        if (err != ESP_OK) {
            ESP_LOGW(kTag, "rmt_transmit failed: %s", esp_err_to_name(err));
            break;
        }
        // One note at a time, so a cancel takes effect within a note.
        rmt_tx_wait_all_done(ch, static_cast<int>(n.duration_ms) + 200);
    }

    // Wait for all queued transmissions to finish before touching the channel.
    // rmt_disable mid-transmission leaves the RMT in a glitch state that
    // produces a saw-like residual waveform on the pin.
    rmt_tx_wait_all_done(ch, 1000);
    rmt_disable(ch);
    gpio_set_level(static_cast<gpio_num_t>(pin_), 0);
    rmt_enable(ch);
    xSemaphoreGive(lock_);
}

// Stops a running melody at the end of its current note and waits for it.
void BuzzerService::cancel_and_wait() {
    if (melody_task_.load() == nullptr) return;
    cancel_ = true;
    for (int i = 0; i < 200 && melody_task_.load() != nullptr; ++i) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    cancel_ = false;
}

void BuzzerService::stop() {
    if (!initialized_) return;
    cancel_and_wait();
}

void BuzzerService::play_toggle_on()  { cancel_and_wait(); play_seq(kToggleOn, 1); }
void BuzzerService::play_toggle_off() { cancel_and_wait(); play_seq(kToggleOff, 1); }
void BuzzerService::play_power_on()   { cancel_and_wait(); play_seq(kPowerOn, 3); }
void BuzzerService::play_power_off()  { cancel_and_wait(); play_seq(kPowerOff, 2); }

void BuzzerService::melody_task_fn(void* arg) {
    auto* self = static_cast<BuzzerService*>(arg);
    self->play_seq(kOdeToJoy, sizeof(kOdeToJoy) / sizeof(kOdeToJoy[0]));
    self->melody_task_ = nullptr;
    vTaskDelete(nullptr);  // the task ends itself, never killed mid-transfer
}

void BuzzerService::play_melody() {
    if (!initialized_) return;
    // Restart from the top if it is already playing.
    cancel_and_wait();
    TaskHandle_t task = nullptr;
    if (xTaskCreate(melody_task_fn, "buzzer_melody", 2048, this, tskIDLE_PRIORITY + 1, &task) == pdPASS) {
        melody_task_ = task;
    }
}

void BuzzerService::prepare_sleep() {
    if (!initialized_ || pin_ < 0) return;
    stop();
    gpio_num_t g = static_cast<gpio_num_t>(pin_);
    esp_rom_gpio_pad_select_gpio(g);
    gpio_hold_dis(g);
    gpio_config_t c = {};
    c.pin_bit_mask = (1ULL << g);
    c.mode = GPIO_MODE_OUTPUT;
    c.pull_up_en = GPIO_PULLUP_DISABLE;
    c.pull_down_en = GPIO_PULLDOWN_DISABLE;
    c.intr_type = GPIO_INTR_DISABLE;
    gpio_config(&c);
    gpio_set_level(g, 0);
    gpio_hold_en(g);
}

}