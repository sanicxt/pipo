#include "pipo/battery_service.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"

namespace pipo {

namespace {

const char* kTag = "pipo_bat";

// Without a 100 nF cap on the 220k/220k divider (110k source impedance), the
// internal ADC S/H cap needs warm-up reads and outlier rejection from BLE/OLED
// switching spikes.
constexpr int kDiscardSamples = 2;
constexpr int kSamples = 32;
constexpr int kTrimCount = 4;
constexpr uint32_t kSampleIntervalMs = 10000;
constexpr uint32_t kLogIntervalMs = 60000;
constexpr float kEmaAlpha = 0.15f;
// Below this the pin is floating or the cell is gone; a protected LiPo cuts
// out near 2.5-3.0 V, so nothing real reads lower.
constexpr int kNoCellMv = 2500;

struct CurvePoint {
    int16_t mv;
    int8_t pct;
};

// Resting single-cell LiPo discharge curve. The knee is around 3.7 V, so a
// straight line from 3.0 to 4.2 V would read far too high through most of
// the discharge.
constexpr CurvePoint kCurve[] = {
    {4200, 100}, {4150, 95}, {4110, 90}, {4080, 85}, {4020, 80}, {3980, 75},
    {3950, 70},  {3910, 65}, {3870, 60}, {3850, 55}, {3840, 50}, {3820, 45},
    {3800, 40},  {3790, 35}, {3770, 30}, {3750, 25}, {3730, 20}, {3710, 15},
    {3690, 10},  {3610, 5},  {3270, 0},
};

adc_oneshot_unit_handle_t as_unit(void* p) { return static_cast<adc_oneshot_unit_handle_t>(p); }
adc_cali_handle_t as_cali(void* p) { return static_cast<adc_cali_handle_t>(p); }

}  // namespace

BatteryService::~BatteryService() { end(); }

int BatteryService::percent_from_mv(int mv) {
    constexpr int n = sizeof(kCurve) / sizeof(kCurve[0]);
    if (mv >= kCurve[0].mv) return 100;
    if (mv <= kCurve[n - 1].mv) return 0;
    for (int i = 1; i < n; ++i) {
        if (mv >= kCurve[i].mv) {
            const CurvePoint& hi = kCurve[i - 1];
            const CurvePoint& lo = kCurve[i];
            return lo.pct + (mv - lo.mv) * (hi.pct - lo.pct) / (hi.mv - lo.mv);
        }
    }
    return 0;
}

void BatteryService::set_calibration(float gain, float offset_mv) {
    if (gain >= 0.5f && gain <= 1.5f) cal_gain_ = gain;
    if (offset_mv >= -500.0f && offset_mv <= 500.0f) cal_offset_mv_ = offset_mv;
    filtered_mv_ = 0.0f;
    if (unit_ != nullptr) sample();
}

bool BatteryService::begin(int gpio, float divider) {
    end();
    adc_unit_t unit_id;
    adc_channel_t channel;
    if (adc_oneshot_io_to_channel(gpio, &unit_id, &channel) != ESP_OK || unit_id != ADC_UNIT_1) {
        // ADC2 shares hardware with the radio and gives no reading while BLE runs.
        ESP_LOGW(kTag, "GPIO%d is not an ADC1 pin, battery reading off", gpio);
        return false;
    }

    adc_oneshot_unit_init_cfg_t unit_cfg = {};
    unit_cfg.unit_id = unit_id;
    unit_cfg.ulp_mode = ADC_ULP_MODE_DISABLE;
    adc_oneshot_unit_handle_t unit = nullptr;
    esp_err_t err = adc_oneshot_new_unit(&unit_cfg, &unit);
    if (err != ESP_OK) {
        ESP_LOGW(kTag, "ADC unit init failed: %s", esp_err_to_name(err));
        return false;
    }

    // 12 dB covers about 0-2.5 V on the C3, enough for 4.2 V through a 1:2 divider.
    adc_oneshot_chan_cfg_t chan_cfg = {};
    chan_cfg.atten = ADC_ATTEN_DB_12;
    chan_cfg.bitwidth = ADC_BITWIDTH_12;
    err = adc_oneshot_config_channel(unit, channel, &chan_cfg);
    if (err != ESP_OK) {
        ESP_LOGW(kTag, "ADC channel config failed: %s", esp_err_to_name(err));
        adc_oneshot_del_unit(unit);
        return false;
    }

    adc_cali_handle_t cali = nullptr;
#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    adc_cali_curve_fitting_config_t cali_cfg = {};
    cali_cfg.unit_id = unit_id;
    cali_cfg.chan = channel;
    cali_cfg.atten = ADC_ATTEN_DB_12;
    cali_cfg.bitwidth = ADC_BITWIDTH_12;
    if (adc_cali_create_scheme_curve_fitting(&cali_cfg, &cali) != ESP_OK) {
        cali = nullptr;
    }
#endif
    if (cali == nullptr) {
        ESP_LOGW(kTag, "no ADC calibration in eFuse, readings will be rough");
    }

    unit_ = unit;
    cali_ = cali;
    channel_ = static_cast<int>(channel);
    gpio_ = gpio;
    divider_ = divider > 0.0f ? divider : 1.0f;
    filtered_mv_ = 0.0f;
    raw_mv_ = 0;
    mv_ = 0;
    pct_ = -1;
    next_sample_ms_ = 0;
    next_log_ms_ = 0;
    sample();
    ESP_LOGI(kTag, "battery on GPIO%d (ADC1 ch%d, divider x%.1f): %s", gpio, channel_,
             static_cast<double>(divider_), status_string().c_str());
    return true;
}

void BatteryService::end() {
#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    if (cali_ != nullptr) adc_cali_delete_scheme_curve_fitting(as_cali(cali_));
#endif
    if (unit_ != nullptr) adc_oneshot_del_unit(as_unit(unit_));
    unit_ = nullptr;
    cali_ = nullptr;
    channel_ = -1;
    raw_mv_ = 0;
    mv_ = 0;
    pct_ = -1;
}

int BatteryService::read_pin_mv() {
    const auto channel = static_cast<adc_channel_t>(channel_);
    // Discard warm-up conversions so the ADC S/H cap settles on high-Z dividers.
    for (int i = 0; i < kDiscardSamples; ++i) {
        int raw = 0;
        (void)adc_oneshot_read(as_unit(unit_), channel, &raw);
    }

    int readings[kSamples];
    int good = 0;
    for (int i = 0; i < kSamples; ++i) {
        int raw = 0;
        if (adc_oneshot_read(as_unit(unit_), channel, &raw) != ESP_OK) continue;
        int mv = 0;
        if (cali_ != nullptr) {
            if (adc_cali_raw_to_voltage(as_cali(cali_), raw, &mv) != ESP_OK) continue;
        } else {
            mv = raw * 2500 / 4095;
        }
        readings[good++] = mv;
    }
    if (good <= 0) return -1;

    // Trimmed mean drops RF/display switching spikes without blocking the loop.
    std::sort(readings, readings + good);
    const int trim = (good > kTrimCount * 2 + 4) ? kTrimCount : 0;
    int sum = 0;
    for (int i = trim; i < good - trim; ++i) {
        sum += readings[i];
    }
    return sum / (good - trim * 2);
}

void BatteryService::sample() {
    const int pin_mv = read_pin_mv();
    if (pin_mv < 0) return;
    const float cell_mv = static_cast<float>(pin_mv) * divider_ * cal_gain_ + cal_offset_mv_;
    raw_mv_ = static_cast<int>(cell_mv + 0.5f);
    // Smooth over several readings so load spikes (BLE, display) do not jitter;
    // a big jump (cell plugged in, charger on) resets the filter.
    if (filtered_mv_ <= 0.0f || std::abs(cell_mv - filtered_mv_) > 300.0f) {
        filtered_mv_ = cell_mv;
    } else {
        filtered_mv_ += (cell_mv - filtered_mv_) * kEmaAlpha;
    }
    mv_ = static_cast<int>(filtered_mv_ + 0.5f);

    if (mv_ < kNoCellMv) {
        pct_ = -1;
        return;
    }
    const int pct = percent_from_mv(mv_);
    // Step only on a 2% change so the clock does not flicker between neighbours.
    if (pct_ < 0 || std::abs(pct - pct_) >= 2 || pct == 0 || pct == 100) {
        pct_ = pct;
    }
}

void BatteryService::poll(uint32_t now_ms) {
    if (unit_ == nullptr) return;
    if (static_cast<int32_t>(now_ms - next_sample_ms_) >= 0) {
        next_sample_ms_ = now_ms + kSampleIntervalMs;
        sample();
    }
    if (static_cast<int32_t>(now_ms - next_log_ms_) >= 0) {
        next_log_ms_ = now_ms + kLogIntervalMs;
        if (pct_ >= 0 && pct_ <= 10) {
            ESP_LOGW(kTag, "battery low: %s", status_string().c_str());
        } else {
            ESP_LOGI(kTag, "%s", status_string().c_str());
        }
    }
}

std::string BatteryService::status_string() const {
    char buf[64];
    if (unit_ == nullptr) {
        std::snprintf(buf, sizeof(buf), "bat:off");
    } else if (pct_ < 0) {
        std::snprintf(buf, sizeof(buf), "bat:none pin=%d mv=%d", gpio_, mv_);
    } else {
        std::snprintf(buf, sizeof(buf), "bat:%d%% mv=%d pin=%d", pct_, mv_, gpio_);
    }
    return buf;
}

}  // namespace pipo
