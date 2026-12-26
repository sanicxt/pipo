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
    // Charge in bars, 0 (empty) to kMaxBars, or -1 when disabled, not read
    // yet, or no cell on the pin. Bars, not a percentage: an ADC behind a
    // 220k divider, read while Pipo draws current from a small cell, is off
    // by 100-200 mV, which is 15-20% on the flat middle of the LiPo curve.
    int bars() const { return bars_; }
    static constexpr int kMaxBars = 4;
    std::string status_string() const;

    // Whether the clock face draws the level; independent of reading it.
    void set_show_on_clock(bool on) { show_on_clock_ = on; }
    bool show_on_clock() const { return show_on_clock_; }
    // Bars for the clock face, -1 to hide it.
    int clock_bars() const { return show_on_clock_ ? bars_ : -1; }

    static int bars_from_mv(int mv);

  private:
    int read_pin_mv();
    void sample();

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
    int bars_ = -1;
    int pending_bars_ = -1;  // a change waiting for kBarConfirmSamples readings
    int pending_count_ = 0;
    uint32_t next_sample_ms_ = 0;
    uint32_t next_log_ms_ = 0;
    bool show_on_clock_ = true;
};

}  // namespace pipo
