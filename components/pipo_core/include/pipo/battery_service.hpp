#pragma once


#include <cstdint>
#include <string>

namespace pipo {

// Reads a LiPo cell through a resistor divider on an ADC1 pin (GPIO0-4 on the
// ESP32-C3) and turns the voltage into a charge estimate.
class BatteryService {
  public:
    ~BatteryService();

    // divider = Vbat / Vpin, e.g. 2.0 for two equal resistors.
    bool begin(int gpio, float divider);
    void end();

    // Two-point linear calibration applied to divider voltage before smoothing.
    void set_calibration(float gain, float offset_mv);
    float cal_gain() const { return cal_gain_; }
    float cal_offset_mv() const { return cal_offset_mv_; }

    // Samples every few seconds and logs now and then; cheap to call per tick.
    void poll(uint32_t now_ms);

    bool enabled() const { return unit_ != nullptr; }
    int pin() const { return gpio_; }
    float divider() const { return divider_; }
    // Cell voltage in mV (smoothed), 0 before the first reading.
    int millivolts() const { return mv_; }
    // Latest unfiltered cell voltage in mV (for multimeter calibration).
    int raw_millivolts() const { return raw_mv_; }
    // 0-100, or -1 when disabled, not read yet, or no cell on the pin.
    int percent() const { return pct_; }
    std::string status_string() const;

    // Whether the clock face draws the level; independent of reading it.
    void set_show_on_clock(bool on) { show_on_clock_ = on; }
    bool show_on_clock() const { return show_on_clock_; }
    // Level for the clock face, -1 to hide it.
    int clock_percent() const { return show_on_clock_ ? pct_ : -1; }

    // Internal learned discharge-cycle state (saved to NVS automatically).
    struct LearningState {
        uint32_t active_s = 0;        // Awake seconds since last charge/cycle start.
        uint32_t cycle_budget_s = 0;  // Learned awake seconds per full cycle (0 = unlearned).
        uint16_t peak_mv = 0;         // Highest resting voltage in the current cycle.
        uint16_t last_mv = 0;         // Last saved cell voltage (detects charging while off).
        uint16_t learned_max_mv = 4180;
        uint16_t learned_min_mv = 3350;
        uint16_t total_cycles = 0;    // Lifetime discharge cycles (drives wear estimate).
        uint8_t cycles = 0;           // Calibration cycles learned (locked at kMaxLearnCycles).
        uint8_t flags = 0;            // bit0: cycle tracking active.
    };

    static constexpr uint8_t kMaxLearnCycles = 3;

    void load_learning(const LearningState& state);
    const LearningState& learning_state() const { return learn_; }
    bool consume_learning_dirty();
    // Called right before deep sleep so elapsed awake time is not lost.
    void prepare_sleep(uint32_t now_ms);
    int remaining_minutes() const;
    int health_percent() const;
    int total_cycles() const { return learn_.total_cycles; }
    bool learning_locked() const { return learn_.cycles >= kMaxLearnCycles; }

    static int percent_from_mv(int mv);

  private:
    int read_pin_mv();
    void sample();
    void update_learning(uint32_t now_ms);
    void commit_cycle_if_valid(int end_mv);
    int estimate_percent(int mv) const;

    void* unit_ = nullptr;  // adc_oneshot_unit_handle_t
    void* cali_ = nullptr;  // adc_cali_handle_t
    int channel_ = -1;
    int gpio_ = -1;
    float divider_ = 2.0f;
    float cal_gain_ = 1.0f;
    float cal_offset_mv_ = 0.0f;
    float filtered_mv_ = 0.0f;
    int raw_mv_ = 0;
    int mv_ = 0;
    int pct_ = -1;
    int cycle_min_mv_ = 0;
    uint32_t next_sample_ms_ = 0;
    uint32_t next_log_ms_ = 0;
    uint32_t last_runtime_ms_ = 0;
    uint32_t last_save_ms_ = 0;
    uint32_t runtime_accum_ms_ = 0;
    bool learning_dirty_ = false;
    bool learning_boot_checked_ = false;
    bool cycle_committed_ = false;
    LearningState learn_{};
    bool show_on_clock_ = true;
};

}  // namespace pipo
