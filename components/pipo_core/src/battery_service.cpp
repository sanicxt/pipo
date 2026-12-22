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
constexpr uint32_t kSaveIntervalMs = 900000;  // Save every 15 min to minimize flash wear.
constexpr uint32_t kMinCycleSeconds = 1800;   // Ignore short bench tests (< 30 min).
constexpr int kMinCycleDropMv = 450;
constexpr int kChargeJumpMv = 200;
constexpr int kLowCommitMv = 3450;
constexpr int kFullResetMv = 4120;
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

void BatteryService::load_learning(const LearningState& state) {
    learn_ = state;
    if (learn_.learned_max_mv < 3900 || learn_.learned_max_mv > 4350) learn_.learned_max_mv = 4180;
    if (learn_.learned_min_mv < 3000 || learn_.learned_min_mv > 3700) learn_.learned_min_mv = 3350;
    if (learn_.cycle_budget_s > 7U * 86400U) learn_.cycle_budget_s = 0;
    learning_boot_checked_ = false;
    cycle_committed_ = false;
    learning_dirty_ = false;
}

bool BatteryService::consume_learning_dirty() {
    if (!learning_dirty_) return false;
    learning_dirty_ = false;
    return true;
}

void BatteryService::prepare_sleep(uint32_t now_ms) {
    if (unit_ == nullptr || pct_ < 0) return;
    update_learning(now_ms);
    learn_.last_mv = static_cast<uint16_t>(mv_);
    learning_dirty_ = true;
}

int BatteryService::remaining_minutes() const {
    if (learn_.cycle_budget_s == 0 || pct_ < 0) return -1;
    if (learn_.active_s >= learn_.cycle_budget_s) return 0;
    return static_cast<int>((learn_.cycle_budget_s - learn_.active_s) / 60U);
}

int BatteryService::health_percent() const {
    if (unit_ == nullptr) return -1;
    // Standard single-cell LiPo ages to ~80% around 500 full cycles.
    const int loss = (static_cast<int>(learn_.total_cycles) * 20) / 500;
    return std::max(0, 100 - loss);
}

void BatteryService::commit_cycle_if_valid(int end_mv) {
    if (cycle_committed_) return;
    if (learn_.peak_mv < 3950) return;
    if ((learn_.peak_mv - end_mv) < kMinCycleDropMv) return;
    if (learn_.active_s < kMinCycleSeconds) return;

    if (learn_.total_cycles < 65535) ++learn_.total_cycles;
    cycle_committed_ = true;
    learning_dirty_ = true;

    // Stop recalibrating after kMaxLearnCycles to avoid continuous drift and extra wear.
    if (learn_.cycles >= kMaxLearnCycles) {
        ESP_LOGI(kTag, "battery cycle #%u recorded (calibration locked, health=%d%%)",
                 static_cast<unsigned>(learn_.total_cycles), health_percent());
        return;
    }

    if (learn_.cycle_budget_s == 0 || learn_.cycles == 0) {
        learn_.cycle_budget_s = learn_.active_s;
        learn_.learned_max_mv = learn_.peak_mv;
        learn_.learned_min_mv = static_cast<uint16_t>(std::max(3000, std::min(3700, end_mv)));
    } else {
        // Blend new completed cycle smoothly until calibration locks.
        learn_.cycle_budget_s = (learn_.cycle_budget_s + learn_.active_s) / 2U;
        learn_.learned_max_mv = static_cast<uint16_t>((learn_.learned_max_mv + learn_.peak_mv) / 2U);
        const int clamped_min = std::max(3000, std::min(3700, end_mv));
        learn_.learned_min_mv = static_cast<uint16_t>((learn_.learned_min_mv + clamped_min) / 2);
    }
    ++learn_.cycles;
    ESP_LOGI(kTag, "learned battery cycle %u/%u: budget=%lum min=%dmV max=%dmV%s",
             static_cast<unsigned>(learn_.cycles),
             static_cast<unsigned>(kMaxLearnCycles),
             static_cast<unsigned long>(learn_.cycle_budget_s / 60U),
             static_cast<int>(learn_.learned_min_mv),
             static_cast<int>(learn_.learned_max_mv),
             learn_.cycles >= kMaxLearnCycles ? " [locked]" : "");
}

int BatteryService::estimate_percent(int mv) const {
    // Shift voltage slightly toward the learned cell range once a cycle exists.
    int adj_mv = mv;
    if (learn_.cycles > 0 && learn_.learned_max_mv > learn_.learned_min_mv + 300) {
        const float span = static_cast<float>(learn_.learned_max_mv - learn_.learned_min_mv);
        const float norm = (static_cast<float>(mv) - learn_.learned_min_mv) / span;
        adj_mv = static_cast<int>(3270.0f + norm * (4200.0f - 3270.0f) + 0.5f);
    }
    const int curve_pct = percent_from_mv(adj_mv);

    // Without a learned cycle (or near empty where voltage safety matters), use the curve alone.
    if (learn_.cycle_budget_s == 0 || mv <= 3500) {
        return curve_pct;
    }

    int timer_pct = 100 - static_cast<int>((learn_.active_s * 100ULL) / learn_.cycle_budget_s);
    timer_pct = std::max(0, std::min(100, timer_pct));
    return (curve_pct * 7 + timer_pct * 3 + 5) / 10;
}

void BatteryService::update_learning(uint32_t now_ms) {
    if (mv_ < kNoCellMv) {
        last_runtime_ms_ = now_ms;
        return;
    }

    if (!learning_boot_checked_) {
        learning_boot_checked_ = true;
        last_runtime_ms_ = now_ms;
        last_save_ms_ = now_ms;
        cycle_min_mv_ = mv_;

        const bool charged_while_off =
            (learn_.last_mv >= kNoCellMv && mv_ >= learn_.last_mv + kChargeJumpMv) ||
            (mv_ >= kFullResetMv && learn_.active_s >= kMinCycleSeconds);
        if (charged_while_off) {
            if (learn_.last_mv >= kNoCellMv) {
                commit_cycle_if_valid(learn_.last_mv);
            }
            learn_.active_s = 0;
            learn_.peak_mv = static_cast<uint16_t>(mv_);
            cycle_min_mv_ = mv_;
            cycle_committed_ = false;
            learn_.flags |= 1U;
            learn_.last_mv = static_cast<uint16_t>(mv_);
            learning_dirty_ = true;
            ESP_LOGI(kTag, "new battery cycle detected on boot (%dmV)", mv_);
            return;
        }
        if ((learn_.flags & 1U) == 0) {
            learn_.flags |= 1U;
            learn_.peak_mv = static_cast<uint16_t>(mv_);
            learn_.active_s = 0;
            learn_.last_mv = static_cast<uint16_t>(mv_);
            learning_dirty_ = true;
        }
        if (mv_ > learn_.peak_mv) learn_.peak_mv = static_cast<uint16_t>(mv_);
        return;
    }

    // Track awake battery runtime in whole seconds (survives 32-bit ms wraparound).
    const uint32_t dt_ms = now_ms - last_runtime_ms_;
    last_runtime_ms_ = now_ms;
    if (dt_ms < 60000U) {
        runtime_accum_ms_ += dt_ms;
        if (runtime_accum_ms_ >= 1000U) {
            learn_.active_s += runtime_accum_ms_ / 1000U;
            runtime_accum_ms_ %= 1000U;
        }
    }

    if (mv_ < cycle_min_mv_ || cycle_min_mv_ == 0) cycle_min_mv_ = mv_;

    // Detect charger/full recharge while awake.
    if ((mv_ >= cycle_min_mv_ + kChargeJumpMv && learn_.active_s >= 300U) ||
        (mv_ >= kFullResetMv && learn_.active_s >= kMinCycleSeconds)) {
        commit_cycle_if_valid(cycle_min_mv_);
        learn_.active_s = 0;
        learn_.peak_mv = static_cast<uint16_t>(mv_);
        cycle_min_mv_ = mv_;
        cycle_committed_ = false;
        learn_.last_mv = static_cast<uint16_t>(mv_);
        learning_dirty_ = true;
        last_save_ms_ = now_ms;
        return;
    }

    if (mv_ > learn_.peak_mv) learn_.peak_mv = static_cast<uint16_t>(mv_);

    // Save the cycle as soon as we reach the low threshold so a BMS cutoff keeps it.
    if (mv_ <= kLowCommitMv) {
        commit_cycle_if_valid(mv_);
    }

    if (static_cast<int32_t>(now_ms - (last_save_ms_ + kSaveIntervalMs)) >= 0) {
        last_save_ms_ = now_ms;
        learn_.last_mv = static_cast<uint16_t>(mv_);
        learning_dirty_ = true;
    }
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
    const int pct = estimate_percent(mv_);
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
    update_learning(now_ms);
    if (static_cast<int32_t>(now_ms - next_log_ms_) >= 0) {
        next_log_ms_ = now_ms + kLogIntervalMs;
        if (pct_ >= 0 && pct_ <= 10) {
            ESP_LOGW(kTag, "battery low: %s", status_string().c_str());
        } else {
            const int rem = remaining_minutes();
            if (rem >= 0) {
                ESP_LOGI(kTag, "%s est=%dm (cyc=%u)", status_string().c_str(), rem,
                         static_cast<unsigned>(learn_.cycles));
            } else {
                ESP_LOGI(kTag, "%s (learning active=%lum)", status_string().c_str(),
                         static_cast<unsigned long>(learn_.active_s / 60U));
            }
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
