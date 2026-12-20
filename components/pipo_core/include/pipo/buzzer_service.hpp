#pragma once

#include "pipo/musical_score_encoder.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <atomic>
#include <cstdint>

namespace pipo {

class BuzzerService {
public:
    // freq_hz 0 is a rest. Note tables must be static: the RMT driver reads
    // a note when it starts playing, not when it is queued.
    using Note = buzzer_musical_score_t;

    void init(int pin);
    void stop();
    void prepare_sleep();

    void play_toggle_on();
    void play_toggle_off();
    void play_power_on();
    void play_power_off();
    void play_melody();
    bool initialized() const { return initialized_; }

private:
    void play_seq(const Note* notes, int count);
    static void melody_task_fn(void* arg);

    int pin_ = -1;
    bool initialized_ = false;
    void* chan_ = nullptr;
    void* encoder_ = nullptr;
    void cancel_and_wait();

    // One sound at a time on the channel; a new sound cancels a melody.
    SemaphoreHandle_t lock_ = nullptr;
    std::atomic<bool> cancel_{false};
    std::atomic<TaskHandle_t> melody_task_{nullptr};
};

}