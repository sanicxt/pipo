#include "pipo/application.hpp"
#include "pipo/boards.hpp"
#include "pipo/ui_screens.hpp"

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_rom_gpio.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"

#include <cstdio>
#include <cstdlib>

namespace pipo {

namespace {

constexpr const char *kTag = "pipo_app";
// NVS namespace from before the project was renamed to Pipo. Kept so saved
// settings (face, gestures, Wi-Fi, BLE name) survive the update.
constexpr const char *kNvsNamespace = "leor";
constexpr uint32_t kPowerOffMessageMs = 320;
constexpr uint32_t kOtaUiFrameMs = 33;
constexpr uint32_t kBleWindowMinMs = 20000;
constexpr uint32_t kBleWindowDefaultMs = 60000;
constexpr uint32_t kTouchDetectWindowMs = 5000;
// Battery saving (battery boards only, except the frame rate).
constexpr uint32_t kFrameMs = 33;           // 30 FPS while something moves
constexpr uint32_t kIdleFrameMs = 50;       // 20 FPS idle face; touch is polled per frame, so not slower
constexpr uint32_t kClockFrameMs = 66;      // the clock redraws only on change
constexpr uint32_t kBusyAfterActivityMs = 5000;  // full rate this long after activity
constexpr uint32_t kDimAfterMs = 120000;    // dim the OLED after 2 min untouched
constexpr uint32_t kQuietLinkAfterMs = 20000;    // slow the BLE link after 20 s without app commands
constexpr uint32_t kDefaultSleepMinutes = 30;    // battery default for auto-sleep (0 = never)
// Resting cell voltage below which WiFi is skipped (see set_power_check).
constexpr int kWifiMinBatteryMv = 3500;
// Resting cell voltage above which a brownout reset is treated as a one-off.
constexpr int kHealthyBatteryMv = 3700;

bool conflicts_with_display_i2c(int pin, const DisplayPanel &display) {
  return pin == display.sda_pin || pin == display.scl_pin;
}

void release_held_pin(int pin) {
  if (pin < 0) {
    return;
  }
  const gpio_num_t gpio = static_cast<gpio_num_t>(pin);
  esp_rom_gpio_pad_select_gpio(gpio);
  gpio_hold_dis(gpio);
}

// The board to claim when none is stored. Firmware from before board
// profiles (the original Leor) kept its pins in NVS instead, so settings
// without a "board" key mean this chip is migrating from it. That firmware
// drove the power rail on GPIO1 unless "pwr_pin" said otherwise, which is
// the leor-legacy wiring; a pipo-v1 needed pwr_pin=0 stored to work at all.
// Only release builds guess; a build for a chosen board keeps its choice.
BoardId first_boot_board(const Preferences &prefs) {
  if (kFirstBootBoard != BoardId::kPipoV1 || !prefs.hasAnyKey()) {
    return kFirstBootBoard;
  }
  if (prefs.getUInt("pwr_pin", 1) == 1) {
    ESP_LOGW(kTag, "settings from the original Leor firmware found: migrating to leor-legacy");
    return BoardId::kLeorLegacy;
  }
  return kFirstBootBoard;
}

} // namespace

void Application::open_ble_window(uint32_t now_ms, bool start_advertising) {
  const bool should_start_advertising = !ble_window_open_;
  ble_window_open_ = true;
  ble_window_started_ms_ = now_ms;
  ble_window_duration_ms_ = std::max(kBleWindowMinMs, preferences_.getUInt("ble_win", kBleWindowDefaultMs));
  ble_window_deadline_ms_ = ble_window_started_ms_ + ble_window_duration_ms_;
  if (start_advertising && should_start_advertising) {
    ble_.start_advertising();
  }
}

void Application::note_activity(uint32_t now_ms) {
  last_activity_ms_ = now_ms;
  reset_sleep_timer(now_ms);
}

void Application::update_power_saving(uint32_t now_ms) {
  // An OLED's current follows its brightness, so after a while untouched
  // drop to a quarter; any activity brings the set brightness back.
  const bool dim = config_.has_battery && !notif_.active && !menu_.is_open() &&
                   now_ms - last_activity_ms_ >= kDimAfterMs;
  if (dim != dimmed_ && display_) {
    dimmed_ = dim;
    const uint8_t contrast = static_cast<uint8_t>(preferences_.getUInt("disp_con", 0x7f));
    display_->set_contrast(dim ? std::max<uint8_t>(1, contrast / 4) : contrast);
  }

  // While the app is open but quiet, a slower link lets the radio sleep.
  if (config_.has_battery && ble_.connected()) {
    ble_.set_link_quiet(now_ms - last_app_command_ms_ >= kQuietLinkAfterMs);
  }

  // Ticks wait longer when nothing moves, so the CPU light-sleeps more.
  const bool busy = now_ms - last_activity_ms_ < kBusyAfterActivityMs ||
                    now_ms - last_face_change_ms_ < kBusyAfterActivityMs ||
                    (eyes_ && eyes_->animating()) || was_tilted_ || power_.is_pressed();
  if (clock_.enabled() && !menu_.is_open()) {
    frame_ms_ = kClockFrameMs;
  } else {
    frame_ms_ = busy || menu_.is_open() ? kFrameMs : kIdleFrameMs;
  }
}

void Application::reset_sleep_timer(uint32_t now_ms) {
  sleep_timer_deadline_ms_ =
      sleep_timer_minutes_ > 0 ? now_ms + sleep_timer_minutes_ * 60000U : 0;
}

void Application::enter_sleep(uint32_t now_ms) {
  if (!power_.can_deep_sleep()) {
    // Checked before the sleep animation so the face and BLE stay up.
    ESP_LOGW(kTag, "deep sleep skipped: %s", power_.touch_enabled() ? "no power control pin" : "no touch pin to wake from");
    sleep_timer_deadline_ms_ = 0;  // don't retry every frame
    return;
  }
  sleep_requested_ = false;
  // do_sleep() does not come back: it sleeps, or restarts if the touch is
  // held through it.
  if (display_ && eyes_) {
    buzzer_.play_power_off();
    // Pipo dozes off (yawn, nod, z's) and the panel fades to dark.
    const uint8_t contrast = static_cast<uint8_t>(preferences_.getUInt("disp_con", 0x7f));
    ui::SleepScreen sleep_ui;
    sleep_ui.begin(eyes_->eye_width(), eyes_->eye_height(), eyes_->space_between(),
                   eyes_->border_radius(), now_ms);
    for (;;) {
      const uint32_t loop_ms = static_cast<uint32_t>(esp_timer_get_time() / 1000ULL);
      const bool more = sleep_ui.frame(*display_, loop_ms);
      display_->set_contrast(static_cast<uint8_t>(contrast * sleep_ui.brightness(loop_ms)));
      if (!more) break;
      vTaskDelay(pdMS_TO_TICKS(33));
    }
    display_->clear();
    display_->send_buffer();
    display_->prepare_sleep();
    ble_.stop();
    power_.do_sleep();
  } else if (display_) {
    display_->clear();
    display_->send_buffer();
    display_->prepare_sleep();
    ble_.stop();
    power_.do_sleep();
  }
}

void draw_ota_screen(DisplayBackend& display, int pct, const char* line1, const char* line2, uint32_t now_ms) {
  display.clear();
  display.set_font_small();

  bool is_error = (line1 != nullptr && std::string(line1).find("FAILED") != std::string::npos);

  if (is_error) {
    display.draw_frame(0, 0, 128, 64);
    display.fill_box(2, 2, 124, 11);
    display.set_color(0);
    const int tw = display.text_width("CRITICAL ERROR");
    display.draw_text((display.width() - tw) / 2, 9, "CRITICAL ERROR");
    display.set_color(1);
    display.set_font_medium();
    const char* msg = line2 ? line2 : "UNKNOWN";
    const int w2 = display.text_width(msg);
    display.draw_text((display.width() - w2) / 2, 40, msg);
  } else if (pct >= 0) {
    // 1. Header (Tightened)
    display.fill_box(0, 0, 128, 11);
    display.set_color(0);
    display.draw_text(4, 9, "RE-FLASHING SYSTEM...");
    display.set_color(1);

    // 2. Data Section (Grid layout)
    display.set_font_medium();
    char pct_buf[12];
    std::snprintf(pct_buf, sizeof(pct_buf), "%d%%", pct);
    display.draw_text(4, 32, pct_buf);

    display.set_font_small();
    if (line2) {
      // Shorter label 'DATA:' and fixed-position values to prevent out-of-bounds
      display.draw_text(60, 22, "DATA:");
      display.draw_text(60, 33, line2);
    }

    // 3. Robust Progress Bar (Moved up slightly)
    display.draw_frame(2, 40, 124, 10);
    const int fill_w = (120 * pct) / 100;
    if (fill_w > 0) {
      display.fill_box(4, 42, fill_w, 6);
      display.set_color(0);
      for (int i = 4; i < 4 + fill_w; i += 5) {
        display.draw_vline(i, 42, 6);
      }
      display.set_color(1);
    }

    // 4. Footer (Moved to bottom pixel)
    if (pct == 100) {
      display.draw_text(30, 62, "[VERIFICATION OK]");
    } else {
      const int dots = (now_ms / 400) % 4;
      char dots_s[8] = "----";
      if (dots > 0) {
        for(int i=0; i<dots; ++i) dots_s[i] = '>';
        dots_s[dots] = '\0';
      }
      display.draw_text(4, 62, "STATUS: BUSY");
      display.draw_text(80, 62, dots_s);
    }
  }

  display.send_buffer();
}

constexpr size_t kTouchCandidatesCount = 10;
constexpr uint8_t kTouchCandidates[kTouchCandidatesCount] = {0, 1, 3, 4, 5, 6, 7, 10, 20, 21};

bool pin_in_use(int pin, const DisplayPanel& display, int buzzer_pin,
                int pwr_ctrl_pin, int battery_pin) {
  if (pin == display.sda_pin || pin == display.scl_pin) return true;
  if (pin == buzzer_pin) return true;
  if (pin == pwr_ctrl_pin) return true;
  // The divider holds the battery pin at half the cell voltage, which reads
  // as a held touch.
  if (pin == battery_pin) return true;
  return false;
}

// poll() is invoked from inside the gyro calibration loop so one 5s window
// runs both concurrently. Pull resistor is set opposite to active_level so
// unwired pins read inactive; a pin needs kDebounceSamples consecutive active
// reads to be accepted (prevents floating-pin false detects).
struct TouchProbe {
  // 255 = not detected yet. GPIO 0 is a valid touch pin, so it cannot be
  // the 'no detection' sentinel.
  static constexpr uint8_t kNotDetected = 255;
  uint8_t active_level = 1;
  bool configured[kTouchCandidatesCount] = {};
  uint8_t stable[kTouchCandidatesCount] = {};
  uint8_t detected_pin = kNotDetected;

  void setup(const DisplayPanel& display, int buzzer_pin, int pwr_ctrl_pin,
             int battery_pin, uint8_t level) {
    active_level = level;
    for (size_t i = 0; i < kTouchCandidatesCount; ++i) {
      const int pin = kTouchCandidates[i];
      if (pin_in_use(pin, display, buzzer_pin, pwr_ctrl_pin, battery_pin)) continue;
      gpio_config_t io = {};
      io.pin_bit_mask = (1ULL << pin);
      io.mode = GPIO_MODE_INPUT;
      io.intr_type = GPIO_INTR_DISABLE;
      if (active_level == 1) {
        io.pull_up_en = GPIO_PULLUP_DISABLE;
        io.pull_down_en = GPIO_PULLDOWN_ENABLE;
      } else {
        io.pull_up_en = GPIO_PULLUP_ENABLE;
        io.pull_down_en = GPIO_PULLDOWN_DISABLE;
      }
      if (gpio_config(&io) == ESP_OK) configured[i] = true;
    }
  }

  uint8_t poll() {
    if (detected_pin != kNotDetected) return detected_pin;
    constexpr uint32_t kDebounceSamples = 5;
    for (size_t i = 0; i < kTouchCandidatesCount; ++i) {
      if (!configured[i]) continue;
      const int pin = kTouchCandidates[i];
      if (gpio_get_level(static_cast<gpio_num_t>(pin)) ==
          static_cast<int>(active_level)) {
        if (++stable[i] >= kDebounceSamples) {
          detected_pin = static_cast<uint8_t>(pin);
          return detected_pin;
        }
      } else {
        stable[i] = 0;
      }
    }
    return kNotDetected;
  }
};

Application::Application() = default;

esp_err_t Application::start() {
  esp_err_t err = nvs_flash_init();
  if (err == ESP_ERR_NVS_NO_FREE_PAGES ||
      err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    ESP_ERROR_CHECK(nvs_flash_erase());
    err = nvs_flash_init();
  }
  if (err != ESP_OK) {
    ESP_LOGE(kTag, "nvs init failed: %s", esp_err_to_name(err));
    return err;
  }

  std::srand(esp_timer_get_time() & 0xffffffff);
  ESP_ERROR_CHECK(preferences_.begin(kNvsNamespace));

  // Which board is this? Claimed once on the first boot and kept across OTA
  // updates; see boards.hpp. Decided before any pin is touched.
  uint32_t board_id = preferences_.getUInt("board", 0);
  if (board_id == 0 || kForceFirstBootBoard) {
    board_id = static_cast<uint32_t>(
        kForceFirstBootBoard ? kFirstBootBoard : first_boot_board(preferences_));
    preferences_.putUInt("board", board_id);
    ESP_LOGW(kTag, "board claimed: %s (id %u)",
             find_board(static_cast<BoardId>(board_id))->name,
             static_cast<unsigned>(board_id));
  }
  if (const BoardProfile* board = find_board(static_cast<BoardId>(board_id))) {
    config_ = board->config;
    config_.board_name = board->name;
    ESP_LOGI(kTag, "board: %s", board->name);
  } else {
    config_ = safe_mode_config();
    config_.board_name = "unknown";
    ESP_LOGE(kTag, "board id %u is unknown to this firmware: safe mode, no pins driven. "
                   "Flash a firmware that knows this board.",
             static_cast<unsigned>(board_id));
  }

#if CONFIG_PM_ENABLE
  // On a battery: 80 MHz cap, 40 MHz when idle, light sleep between frames.
  // On USB: no power saving, the CPU stays at 160 MHz for smoother frames.
  esp_pm_config_t pm_config = {};
  if (config_.has_battery) {
    pm_config = {.max_freq_mhz = 80, .min_freq_mhz = 40, .light_sleep_enable = true};
  } else {
    pm_config = {.max_freq_mhz = 160, .min_freq_mhz = 160, .light_sleep_enable = false};
  }
  ESP_ERROR_CHECK(esp_pm_configure(&pm_config));
  ESP_LOGI(kTag, "power: %s", config_.has_battery ? "battery (power saving on)" : "USB (power saving off)");
#endif

  // Pins and peripherals come from config.hpp only; the hold time is a
  // behaviour setting and stays adjustable.
  config_.sleep_hold_ms = preferences_.getUInt("touch_ms", config_.sleep_hold_ms);
  const std::string wifi_mode = preferences_.getString("wifi_mode", "off");

  if (config_.touch_mode != TouchMode::kFixed) {
    config_.touch_pin = 255;
  }

  if (config_.touch_pin != 255 &&
      conflicts_with_display_i2c(static_cast<int>(config_.touch_pin),
                                 config_.display)) {
    ESP_LOGW(kTag,
             "wake pin %d conflicts with display I2C pins (SDA=%d, SCL=%d), "
             "reverting to disabled",
             static_cast<int>(config_.touch_pin), config_.display.sda_pin,
             config_.display.scl_pin);
    config_.touch_pin = 255;
  }

  if (conflicts_with_display_i2c(config_.power_rail_pin, config_.display)) {
    ESP_LOGW(kTag,
             "power control pin %d conflicts with display I2C pins (SDA=%d, "
             "SCL=%d), disabling power pin",
             config_.power_rail_pin, config_.display.sda_pin,
             config_.display.scl_pin);
    config_.power_rail_pin = -1;
  }

  // The gauge only means something when the board runs from a cell.
  config_.has_battery_gauge = config_.has_battery && config_.has_battery_gauge;
  if (config_.has_battery_gauge) {
    const int bp = config_.battery_adc_pin;
    const char* clash = nullptr;
    if (bp == config_.display.sda_pin || bp == config_.display.scl_pin) clash = "display I2C";
    else if (bp == config_.power_rail_pin) clash = "power control";
    else if (bp == config_.buzzer_pin) clash = "buzzer";
    else if (bp == static_cast<int>(config_.touch_pin)) clash = "touch";
    if (clash != nullptr) {
      ESP_LOGW(kTag, "battery pin %d is the %s pin, battery reading off", bp, clash);
      config_.has_battery_gauge = false;
    }
  }

  gpio_deep_sleep_hold_dis();
  release_held_pin(config_.display.sda_pin);
  release_held_pin(config_.display.scl_pin);
  if (config_.buzzer_pin >= 0) release_held_pin(config_.buzzer_pin);

  power_.init(config_.touch_pin, config_.touch_active_level,
              config_.sleep_hold_ms, config_.power_rail_pin, config_.status_led_pin);
  power_.set_i2c_pins(config_.display.sda_pin, config_.display.scl_pin);
  power_.arm(1000, 0);
  // The PNP rail takes about 1 s to settle; probing sooner makes the OLED and
  // IMU look absent on a cold boot.
  if (power_.power_control_enabled()) {
    vTaskDelay(pdMS_TO_TICKS(1000));
  }

  hw_.touch = power_.touch_enabled() ? HwState::kPresent : HwState::kAbsent;
  hw_.power = power_.power_control_enabled() ? HwState::kPresent : HwState::kAbsent;

  battery_.set_show_on_clock(config_.show_battery_on_clock);
  battery_.set_calibration(preferences_.getFloat("bat_gain", 1.0f),
                           preferences_.getFloat("bat_off", 0.0f));
  // After the rail settles, so the first reading is not taken on a sagging supply.
  if (config_.has_battery_gauge &&
      battery_.begin(config_.battery_adc_pin, config_.battery_divider_ratio)) {
    hw_.battery = battery_.bars() >= 0 ? HwState::kPresent : HwState::kProbeFailed;
  }

  // Safe mode has no display pins, so it must not touch I2C at all.
  const bool has_display_pins = config_.display.sda_pin >= 0 && config_.display.scl_pin >= 0;
  display_ = std::make_unique<U8g2DisplayBackend>();
  const bool display_ok = has_display_pins && display_->init(config_.display);
  if (!display_ok) {
    ESP_LOGW(kTag,
             "display init failed, falling back to null backend (%s, SDA=%d, "
             "SCL=%d, addr=0x%02x)",
             config_.display.driver == PanelDriver::kSsd1306
                 ? "ssd1306"
                 : "sh1106",
             config_.display.sda_pin, config_.display.scl_pin,
             config_.display.i2c_address);
    display_ = std::make_unique<NullDisplayBackend>();
    display_->init(config_.display);
  }
  hw_.display = display_ok ? HwState::kPresent : HwState::kProbeFailed;

  // A brownout on a battery means the cell couldn't feed the radio. Booting
  // straight back into BLE (RF calibration, then advertising) browns out
  // again and loops until the cell is flat, so say so and sleep; a touch
  // wakes Pipo for another try. A gauge that reads a healthy cell means the
  // dip was a one-off, so boot normally then.
  if (config_.has_battery && esp_reset_reason() == ESP_RST_BROWNOUT && power_.can_deep_sleep()) {
    const int mv = battery_.enabled() ? battery_.millivolts() : 0;
    if (mv == 0 || mv < kHealthyBatteryMv) {
      ESP_LOGW(kTag, "brownout reset on battery (%d mV): sleeping until touched", mv);
      if (display_ok) {
        display_->clear();
        display_->set_font_small();
        const char* l1 = "low power";
        const char* l2 = "charge me, then tap";
        display_->draw_text((display_->width() - display_->text_width(l1)) / 2, 28, l1);
        display_->draw_text((display_->width() - display_->text_width(l2)) / 2, 44, l2);
        display_->send_buffer();
        vTaskDelay(pdMS_TO_TICKS(3000));
        display_->clear();
        display_->send_buffer();
        display_->prepare_sleep();
      }
      power_.do_sleep();  // a touch held through it restarts Pipo for another try
    }
  }

  // Pipo wakes up on screen while the hardware comes up. boot_play() keeps
  // the eyes animating through what used to be plain delays.
  ui::BootScreen boot_ui;
  auto boot_ms = [] { return static_cast<uint32_t>(esp_timer_get_time() / 1000ULL); };
  auto boot_play = [&](uint32_t ms) {
    if (!display_ok) return;
    const uint32_t end = boot_ms() + ms;
    do {
      boot_ui.frame(*display_, boot_ms());
      vTaskDelay(pdMS_TO_TICKS(33));
    } while (static_cast<int32_t>(end - boot_ms()) > 0);
  };
  boot_ui.set(3, "mmh...", ui::BootMood::kSleepy);
  boot_play(800);
  boot_ui.set(6, "", ui::BootMood::kYawn);
  boot_play(800);
  boot_ui.set(8, "oh! hi hi", ui::BootMood::kAwake);
  boot_play(450);

  // Gyro calibration and touch auto-detection run concurrently in one 5s
  // window. The touch_probe callback is polled each IMU calibration iteration;
  // a display=nullptr suppresses init_mpu's internal screen so the PIPO boot
  // screen stays visible. Running them together avoids a separate 10s touch
  // window and the earlier race where MPU I2C traffic was misread as a press.
  TouchProbe touch_probe{};
  const bool want_touch_detect = (config_.touch_mode == TouchMode::kDetect);
  if (want_touch_detect) {
    touch_probe.setup(config_.display, config_.buzzer_pin,
                      config_.power_rail_pin,
                      config_.has_battery_gauge ? config_.battery_adc_pin : -1,
                      config_.touch_active_level);
  }

  const char* cal_text = want_touch_detect ? "hold me still~ boop?" : "hold me still~";
  boot_ui.set(10, cal_text, ui::BootMood::kFocus);

  // Called on every calibration step: animates the screen (~30 fps) and, when
  // the touch pin is unknown, polls the probe in the same window.
  std::function<uint8_t(int)> probe_cb =
      [&, last_frame = 0U](int pct) mutable -> uint8_t {
    const uint32_t now = boot_ms();
    if (display_ok && now - last_frame >= 33) {
      last_frame = now;
      boot_ui.set(10 + pct * 45 / 100, cal_text, ui::BootMood::kFocus);
      boot_ui.frame(*display_, now);
    }
    return want_touch_detect ? touch_probe.poll() : 0;
  };
  gesture_.start(config_.simulate_imu, config_.display.sda_pin,
                 config_.display.scl_pin, nullptr, probe_cb);
  if (gesture_.mpu_available()) {
    hw_.gyro = HwState::kPresent;
  } else if (gesture_.mpu_whoami_ok()) {
    hw_.gyro = HwState::kProbeFailed;
  } else {
    hw_.gyro = HwState::kAbsent;
  }
  if (hw_.gyro != HwState::kPresent && !config_.simulate_imu) {
    boot_ui.set(55, hw_.gyro == HwState::kAbsent ? "no gyro, oh well" : "my gyro is sulking",
                ui::BootMood::kWorried);
    boot_play(700);
  }
  gesture_.restore(preferences_.getBool("gm", true),
                    preferences_.getUInt("grt", 1500),
                    preferences_.getUInt("gcf", 70),
                    preferences_.getUInt("gcd", 1500),
                    preferences_.getString("ga", ""));
  gesture_.set_inverted(preferences_.getBool("ginv", false));
  gesture_.set_shake_threshold(preferences_.getFloat("gst", 200.0f));
  gesture_.set_pat_threshold(preferences_.getFloat("gpt", 0.32f));
  gesture_.set_swipe_threshold(preferences_.getFloat("gvt", 0.45f));
  gesture_.set_touch_threshold(preferences_.getFloat("gtt", 0.05f));
  gesture_.set_pickup_tilt_deg(preferences_.getFloat("gtd", 30.0f));
  gesture_.set_touch_min_taps(static_cast<uint8_t>(preferences_.getUInt("gtn", 1)));

  if (want_touch_detect && touch_probe.detected_pin == TouchProbe::kNotDetected) {
    const uint32_t window_deadline_ms =
        static_cast<uint32_t>(esp_timer_get_time() / 1000ULL) + kTouchDetectWindowMs;
    boot_ui.set(58, "boop my head!", ui::BootMood::kLookDown);
    uint32_t last_draw_ms = 0;
    while (touch_probe.detected_pin == TouchProbe::kNotDetected) {
      const uint32_t now_ms = boot_ms();
      if (now_ms >= window_deadline_ms) break;
      if (display_ok && now_ms - last_draw_ms >= 33) {
        last_draw_ms = now_ms;
        boot_ui.frame(*display_, now_ms);
      }
      touch_probe.poll();
      vTaskDelay(pdMS_TO_TICKS(10));
    }
  }

  if (want_touch_detect) {
    const uint8_t detected = touch_probe.detected_pin;
    if (detected != TouchProbe::kNotDetected) {
      config_.touch_pin = detected;
      ESP_LOGW(kTag, "auto-detected touch pin %u", detected);
      power_.init(detected, config_.touch_active_level, config_.sleep_hold_ms,
                  config_.power_rail_pin, config_.status_led_pin);
      power_.set_i2c_pins(config_.display.sda_pin, config_.display.scl_pin);
      power_.arm(1000, 0);
      hw_.touch = HwState::kPresent;
    }
  }

  if (hw_.touch == HwState::kPresent) {
    if (want_touch_detect) {
      boot_ui.set(62, "eep! found you", ui::BootMood::kHappy);
      boot_play(500);
    }
  } else {
    boot_ui.set(62, "no boops today", ui::BootMood::kWorried);
    boot_play(500);
  }

  eyes_ = std::make_unique<MochiEyesEngine>(*display_);
  eyes_->begin();
  eyes_->set_width(preferences_.getInt("ew", 36),
                   preferences_.getInt("ew", 36));
  eyes_->set_height(preferences_.getInt("eh", 36),
                    preferences_.getInt("eh", 36));
  eyes_->set_space_between(preferences_.getInt("es", 10));
  eyes_->set_border_radius(preferences_.getInt("er", 8),
                           preferences_.getInt("er", 8));
  eyes_->set_mouth_size(preferences_.getInt("mw", 20), 6);
  eyes_->setGazeSpeed(static_cast<float>(preferences_.getInt("gs", 6)));
  eyes_->setOpennessSpeed(static_cast<float>(preferences_.getInt("os", 12)));
  eyes_->setSquishSpeed(static_cast<float>(preferences_.getInt("ss", 10)));
  eyes_->set_autoblinker(true, static_cast<float>(preferences_.getInt("bi", 3)), 3.0f);
  eyes_->set_breathing(preferences_.getBool("br_en", true),
                       preferences_.getFloat("br_int", 0.08f),
                       preferences_.getFloat("br_spd", 0.3f));
  eyes_->set_transition_style(static_cast<int>(preferences_.getUInt("tr", 0)));
  eyes_->set_depth_amount(static_cast<float>(preferences_.getUInt("dep", 60)) / 100.0f);
  eyes_->set_eye_edges(static_cast<int>(preferences_.getUInt("ee", 1)));

  if (conflicts_with_display_i2c(config_.buzzer_pin, config_.display)) {
    ESP_LOGW(kTag, "buzzer pin %d conflicts with I2C, disabling buzzer", config_.buzzer_pin);
    config_.buzzer_pin = -1;
  }
  buzzer_.init(config_.buzzer_pin);
  hw_.buzzer = buzzer_.initialized() ? HwState::kPresent : HwState::kAbsent;
  buzzer_.play_power_on();
  if (buzzer_.initialized()) {
    boot_ui.set(75, "la la la~", ui::BootMood::kHappy);
    boot_play(450);
  }

  // Before the WiFi sync below, which sets the clock and saves its state.
  clock_.restore(preferences_.getBool("clk_on", false),
                 preferences_.getBool("clk_24", true),
                 static_cast<int16_t>(preferences_.getInt("clk_tz", 0)),
                 preferences_.getULong64("clk_epoch", 0),
                 preferences_.getUInt("clk_sec", 0));
  was_clock_enabled_ = clock_.enabled();

  wifi_.init(preferences_);
  wifi_.set_poster([this](std::function<void()> fn) {
    std::lock_guard<std::mutex> lock(cmd_mutex_);
    posted_.push_back(std::move(fn));
  });
  // A low cell can't feed WiFi's TX bursts without browning out; without a
  // gauge there is nothing to check, and the capped TX power has to do.
  wifi_.set_power_check([this]() {
    const int mv = battery_.enabled() ? battery_.millivolts() : 0;
    return mv == 0 || mv >= kWifiMinBatteryMv;
  });
  wifi_.set_time_callback([this](uint64_t epoch_ms) {
    clock_.set_from_epoch_ms(epoch_ms, static_cast<int16_t>(preferences_.getInt("clk_tz", 0)));
  });

  if (wifi_mode == "on" && wifi_.configured() && wifi_.power_ok()) {
    boot_ui.set(85, "what time is it?", ui::BootMood::kAwake);
    boot_play(100);
    // Still before BLE starts, so the two radios never draw on the battery
    // together, but on its own task: this can take 20 s, and Pipo should
    // keep moving meanwhile.
    bool wifi_ok = false;
    bool finished = false;
    if (wifi_.sync_async([&](const std::string &result) {
          wifi_ok = result == "wifi sync ok";
          finished = true;
        })) {
      while (!finished) {
        if (display_ok) boot_play(33);
        else vTaskDelay(pdMS_TO_TICKS(33));
        run_queued_commands(boot_ms());  // delivers the result
      }
    }
    boot_ui.set(92, wifi_ok ? "got it!" : "no wifi, oh well",
                wifi_ok ? ui::BootMood::kHappy : ui::BootMood::kWorried);
    boot_play(700);
  }

  boot_ui.set(100, "hiii!", ui::BootMood::kHappy);
  boot_play(1100);

  shuffle_.restore(preferences_.getBool("shuf_en", true),
                   preferences_.getUInt("shuf_emin", 2000),
                   preferences_.getUInt("shuf_emax", 5000),
                   preferences_.getUInt("shuf_nmin", 2000),
                   preferences_.getUInt("shuf_nmax", 5000));
  // Sync both fields so the first tick does not overwrite the NVS value with 0.
  sleep_timer_minutes_ = preferences_.getUInt("sleep_timer", config_.has_battery ? kDefaultSleepMinutes : 0);
  sleep_timer_setting_ = sleep_timer_minutes_;
  reset_sleep_timer(static_cast<uint32_t>(esp_timer_get_time() / 1000ULL));

  commands_ = std::make_unique<CommandRouter>(preferences_, config_.display,
                                               *display_, *eyes_, gesture_,
                                               shuffle_, clock_, power_, ble_,
                                               buzzer_, hw_, wifi_);
  commands_->set_notif_overlay(&notif_);
  commands_->set_battery(&battery_);
  commands_->set_runtime_config(&config_);
  commands_->set_buzzer_callback([this](bool on) {
      if (on) buzzer_.play_toggle_on();
      else buzzer_.play_toggle_off();
  });
  commands_->set_sleep_callback([this]() {
      sleep_requested_ = true;
      sleep_requested_at_ms_ = static_cast<uint32_t>(esp_timer_get_time() / 1000ULL);
  });

  power_.set_sleep_prepare_callback([this]() {
      buzzer_.stop();
      buzzer_.prepare_sleep();
  });

  const std::string ble_name = preferences_.getString("ble_name", "Pipo");
  ble_.set_low_power_radio(config_.has_battery);
  ESP_ERROR_CHECK(ble_.start(ble_name, [this](const std::string &cmd) {
    constexpr size_t kMaxQueued = 16;
    std::lock_guard<std::mutex> lock(cmd_mutex_);
    if (cmd_queue_.size() >= kMaxQueued) cmd_queue_.pop_front();
    cmd_queue_.push_back(cmd);
    return std::string();  // the reply is notified from the main loop
  }));
  // Advertise at boot for the BLE window; touch re-opens it later.
  open_ble_window(static_cast<uint32_t>(esp_timer_get_time() / 1000ULL), true);
  display_->set_contrast(static_cast<uint8_t>(preferences_.getUInt("disp_con", 0x7f)));

  ESP_LOGI(kTag, "application started");
  return ESP_OK;
}

void Application::run_queued_commands(uint32_t now_ms) {
  std::deque<std::string> batch;
  std::deque<std::function<void()>> posted;
  {
    std::lock_guard<std::mutex> lock(cmd_mutex_);
    batch.swap(cmd_queue_);
    posted.swap(posted_);
  }
  for (const auto &fn : posted) fn();
  if (!batch.empty()) settings_dirty_ = true;
  for (const std::string &cmd : batch) {
    const std::string response = commands_->handle(cmd, now_ms);
    if (!response.empty()) ble_.notify_status(response);
    // Interactive commands are activity (undim, sleep timer, frame rate,
    // screen off); the app's status polls are not. Forwarded phone
    // notifications light the screen only while they show, and the clock
    // sync the app sends on every (re)connect isn't a person either.
    if (cmd != "s:" && cmd != "bat" && cmd != "bat:" && cmd != "gcal:status") {
      if (cmd.rfind("notify:", 0) != 0 && cmd.rfind("clock:sync=", 0) != 0) note_activity(now_ms);
      last_app_command_ms_ = now_ms;
    }
  }
}

void Application::tick() {
  uint32_t now_ms = static_cast<uint32_t>(esp_timer_get_time() / 1000ULL);
  frame_ms_ = kFrameMs;  // screens that return early (OTA, notices) animate at full rate
  ble_.poll();
  run_queued_commands(now_ms);
  battery_.poll(now_ms);
  const bool ota_active = ble_.ota().in_progress() || ble_.ota().reboot_pending() || ble_.ota().error_pending();
  if (settings_dirty_) {
    settings_dirty_ = false;
    ble_win_setting_ms_ = std::max(kBleWindowMinMs, preferences_.getUInt("ble_win", kBleWindowDefaultMs));
    sleep_timer_setting_ = preferences_.getUInt("sleep_timer", config_.has_battery ? kDefaultSleepMinutes : 0);
    screen_off_minutes_ = preferences_.getUInt("scr_off", 0);
  }

  if (ble_window_open_) {
    const uint32_t desired_duration_ms = ble_win_setting_ms_;
    if (desired_duration_ms != ble_window_duration_ms_) {
      ble_window_duration_ms_ = desired_duration_ms;
      ble_window_deadline_ms_ = ble_window_started_ms_ + ble_window_duration_ms_;
    }
  }

  // Without touch nothing could reopen the window, and on USB there is no
  // reason to save the radio, so advertising then stays on.
  if (hw_.touch == HwState::kAbsent || !config_.has_battery) {
    if (!ble_.advertising_enabled()) {
      ble_window_open_ = true;
      ble_.start_advertising();
    }
  } else if (ble_window_open_ && !ota_active && !ble_.connected() &&
             static_cast<int32_t>(now_ms - ble_window_deadline_ms_) >= 0) {
    ble_.stop(false);
    ble_window_open_ = false;
  }

  // Re-open the BLE window when a connection drops so the device stays
  // discoverable without needing a touch press.
  const bool ble_connected = ble_.connected();
  if (was_ble_connected_ && !ble_connected && !ota_active) {
    open_ble_window(now_ms, true);
  }
  if (ble_connected != was_ble_connected_) last_app_command_ms_ = now_ms;
  // A connected phone (the Android app forwarding notifications) keeps Pipo
  // awake; the countdown starts over once it leaves.
  if (ble_connected) reset_sleep_timer(now_ms);
  was_ble_connected_ = ble_connected;

  // --- OTA Priority Bypass ---
  // If an OTA update is active or finished and waiting to reboot, we suspend
  // all normal rendering and logic (IMU, gestures, splines) to speed up BLE transfer.
  if (ota_active) {
    if (display_) {
      if (ble_.ota().error_pending()) {
        draw_ota_screen(*display_, 0, "OTA FAILED", ble_.ota().error_message() ? ble_.ota().error_message() : "Unknown", now_ms);
      } else {
        int pct = ble_.ota().progress_percent();
        if (ble_.ota().reboot_pending()) {
          pct = 100;
          draw_ota_screen(*display_, pct, "OTA SUCCESS", "Rebooting...", now_ms);
        } else {
          char msg[48];
          const uint32_t kb_done = ble_.ota().bytes_received() / 1024U;
          if (ble_.ota().progress_known()) {
            const uint32_t kb_total = ble_.ota().expected_size() / 1024U;
            std::snprintf(msg, sizeof(msg), "%lu/%lu KB",
                          static_cast<unsigned long>(kb_done),
                          static_cast<unsigned long>(kb_total));
          } else {
            std::snprintf(msg, sizeof(msg), "%lu KB",
                          static_cast<unsigned long>(kb_done));
          }
          draw_ota_screen(*display_, pct, nullptr, msg, now_ms);
        }
      }
    }
    vTaskDelay(pdMS_TO_TICKS(kOtaUiFrameMs));
    return;
  }
  // ---------------------------

  const uint32_t sleep_timer = sleep_timer_setting_;
  if (sleep_timer != sleep_timer_minutes_) {
    sleep_timer_minutes_ = sleep_timer;
    reset_sleep_timer(now_ms);
  }
  if (sleep_requested_ && !ota_active &&
      static_cast<int32_t>(now_ms - sleep_requested_at_ms_) >= 150) {
    enter_sleep(now_ms);
    return;
  }
  if (sleep_timer_deadline_ms_ != 0 &&
      static_cast<int32_t>(now_ms - sleep_timer_deadline_ms_) >= 0) {
    enter_sleep(now_ms);
    return;
  }

  ButtonEvent btn = power_.poll(now_ms);
  if (btn != ButtonEvent::kNone || power_.is_pressed()) {
    note_activity(now_ms);
  }
  if (btn == ButtonEvent::kShortPress) {
    if (now_ms - last_short_press_ms_ < kDoubleTapThresholdMs) {
      // Double tap detected
      if (menu_.is_open()) {
        menu_.close();
      }
      last_short_press_ms_ = 0; // Reset
    } else {
      last_short_press_ms_ = now_ms;
      open_ble_window(now_ms, true);
      if (menu_.is_open()) {
        menu_.on_short_press(now_ms);
      }
    }
  } else if (btn == ButtonEvent::kLongPress) {
    menu_.on_long_press(now_ms);
    last_short_press_ms_ = 0;
  }

  if (menu_.is_open() && (now_ms - menu_.last_activity_ms() > MenuService::kTimeoutMs)) {
    menu_.close();
  }

  MenuAction action = menu_.consume_action();
  switch (action) {
  case MenuAction::kToggleMode: {
    bool new_state = !clock_.enabled();
    clock_.set_enabled(new_state);
    preferences_.putBool("clk_on", new_state);
    break;
  }
  case MenuAction::kPowerOff:
    enter_sleep(now_ms);
    return;
  default:
    break;
  }

  // --- Screen off ---
  // Left alone long enough, the panel and the IMU power down while BLE
  // stays up; a touch, an app command or a notice turns the screen back on.
  const bool screen_off = screen_off_minutes_ > 0 && !notif_.active && !menu_.is_open() &&
                          !gesture_.calibrating() &&
                          now_ms - last_activity_ms_ >= screen_off_minutes_ * 60000U;
  if (screen_off != screen_off_ && display_) {
    screen_off_ = screen_off;
    display_->set_power_save(screen_off);
    if (screen_off) {
      gesture_.set_suspended(true);
      gesture_.set_doze(true);  // picking Pipo up turns the screen back on
    } else {
      clock_.invalidate();  // the clock only redraws on change
    }
  }
  if (screen_off_ && gesture_.poll_pickup()) note_activity(now_ms);
  if (screen_off_) {
    update_power_saving(now_ms);
    frame_ms_ = kClockFrameMs;  // still polls touch every frame
    return;
  }
  // ------------------

  // --- Notification Overlay Bypass ---
  if (notif_.active) {
    update_power_saving(now_ms);  // undims for the notice before the early return
    if (notif_.expired(now_ms)) {
      notif_.dismiss();
    } else {
      // A tap on the head dismisses any notice; for a call it only quiets
      // Pipo, the phone keeps ringing.
      if (btn != ButtonEvent::kNone) {
        notif_.dismiss();
      }
      if (notif_.active) {
        char clock_text[8];
        clock_.format_time(clock_text, sizeof(clock_text));
        display_->clear();
        draw_notification(*display_, notif_, now_ms, clock_text);
        display_->send_buffer();
        return;
      }
    }
  }
  // -----------------------------------

  if (gesture_.calibrating()) {
    std::string cal_result = gesture_.calibration_tick(now_ms, power_.is_pressed());
    if (!cal_result.empty()) {
      // Persist calibrated thresholds
      int idx = gesture_.calibration_gesture_index();
      float new_thresh = gesture_.calibration_new_threshold();
      switch (idx) {
        case 0:
          // Without an IMU, pat calibration sets the taps per pat instead.
          if (gesture_.mpu_available()) {
            preferences_.putFloat("gpt", new_thresh);
          } else {
            preferences_.putUInt("gtn", gesture_.touch_min_taps());
          }
          break;
        case 1: preferences_.putFloat("gst", new_thresh); break;
        case 2: preferences_.putFloat("gvt", new_thresh); break;
        case 3: preferences_.putFloat("gtd", new_thresh); break;
      }
      ble_.notify_status(cal_result);
      gesture_.abort_calibration();
    }
    // Draw calibration screen on OLED
    if (gesture_.calibrating() && display_) {
      const char* gesture_name = "unknown";
      switch (gesture_.calibration_gesture_index()) {
        case 0: gesture_name = "Pat"; break;
        case 1: gesture_name = "Shake"; break;
        case 2: gesture_name = "Swipe"; break;
        case 3: gesture_name = "Pickup"; break;
      }
      const auto phase = gesture_.calibration_phase();
      const uint32_t capture_ms = gesture_.calibration_progress_ms();

      display_->clear();
      display_->set_font_small();

      // Title
      const char* title = "CALIBRATING";
      int tw = display_->text_width(title);
      display_->draw_text((display_->width() - tw) / 2, 10, title);

      // Gesture name
      tw = display_->text_width(gesture_name);
      display_->draw_text((display_->width() - tw) / 2, 18, gesture_name);

      // Phase indicator
      const char* phase_str = "";
      switch (phase) {
        case CalibrationPhase::kWait: phase_str = "Get ready..."; break;
        case CalibrationPhase::kCapturing:
          { char buf[32];
            std::snprintf(buf, sizeof(buf), "Capturing %lums", static_cast<unsigned long>(capture_ms));
            phase_str = buf;
            break; }
        case CalibrationPhase::kComplete: phase_str = "Complete!"; break;
        default: break;
      }
      tw = display_->text_width(phase_str);
      display_->draw_text((display_->width() - tw) / 2, 32, phase_str);

      // Progress bar
      int bar_x = 14, bar_y = 40, bar_w = 100, bar_h = 8;
      display_->draw_frame(bar_x, bar_y, bar_w, bar_h);
      int fill = 0;
      switch (phase) {
        case CalibrationPhase::kWait:
          fill = 10; break;
        case CalibrationPhase::kCapturing:
          fill = 10 + (90 * (int)capture_ms) / 3000;
          if (fill > 100) fill = 100;
          break;
        case CalibrationPhase::kComplete:
          fill = 100; break;
        default: break;
      }
      if (fill > 0) {
        display_->fill_rbox(bar_x + 2, bar_y + 2, ((bar_w - 4) * fill) / 100, bar_h - 4, 2);
      }

      // Peak value during capture
      if (phase == CalibrationPhase::kCapturing) {
        char peak_buf[32];
        std::snprintf(peak_buf, sizeof(peak_buf), "Peak:%.3f", 
                      (double)gesture_.calibration_peak());
        tw = display_->text_width(peak_buf);
        display_->draw_text((display_->width() - tw) / 2, 52, peak_buf);
      }

      display_->send_buffer();
    }
  } else {
    if (hw_.gyro == HwState::kPresent && !gesture_.mpu_available()) {
      hw_.gyro = HwState::kAbsent;
    }
    gesture_.set_menu_hold_ms(power_.hold_ms());
    const std::string gesture_cmd = gesture_.poll(now_ms, power_.is_pressed());
    const std::string gesture_name = gesture_.take_event();
    if (!gesture_name.empty()) {
      note_activity(now_ms);
      ble_.notify_gesture(gesture_name);
    }
    const std::string gesture_debug = gesture_.take_debug();
    if (!gesture_debug.empty() && ble_.connected()) ble_.notify_status(gesture_debug);
    if (!gesture_cmd.empty() && !clock_.enabled() && !menu_.is_open()) {
      // Not manual: a reaction is a moment, so shuffle carries on after it.
      const std::string before = commands_->face();
      commands_->handle(gesture_cmd, now_ms, false);
      reaction_face_ = commands_->face() != before ? commands_->face() : std::string();
      face_before_reaction_ = before;
    }
  }
  if (gesture_.take_reaction_end()) reaction_over_ = true;
  if (reaction_over_ && !clock_.enabled()) {
    // Put back the face the reaction replaced, unless the app has changed it
    // since. An expression command closes the clock, so that waits for the
    // clock to be left.
    if (!reaction_face_.empty() && commands_->face() == reaction_face_) {
      commands_->handle(face_before_reaction_, now_ms, false);
    }
    reaction_face_.clear();
    reaction_over_ = false;
  }

  // --- Tilt Compensation (Passive) ---
  // Gaze is only written while actually tilted; writing (0,0) every tick
  // when flat would fight idle wandering and expression gaze positions.
  if (!clock_.enabled() && !menu_.is_open() && eyes_) {
    if (gesture_.matching_enabled() && !gesture_.suspended()) {
      float p = gesture_.pitch();
      float r = gesture_.roll();
      if (std::abs(p) > 10.0f || std::abs(r) > 10.0f) {
          // Simple mapping: 45 deg tilt = 0.5 gaze offset
          float gx = std::clamp(-r / 45.0f, -0.6f, 0.6f);
          float gy = std::clamp(-p / 45.0f, -0.6f, 0.6f);
          eyes_->set_gaze_manual(gx, gy);
          eyes_->set_imu_tilt(p, r);  // leans the head (scaled by depth)
          was_tilted_ = true;
      } else if (was_tilted_) {
          eyes_->set_gaze_manual(0.0f, 0.0f);
          eyes_->set_imu_tilt(0.0f, 0.0f);
          was_tilted_ = false;
      }
    } else if (was_tilted_) {
      eyes_->set_gaze_manual(0.0f, 0.0f);
      eyes_->set_imu_tilt(0.0f, 0.0f);
      was_tilted_ = false;
    }
  }
  // -----------------------------------

  const char *shuffle_cmd = nullptr;
  if (!clock_.enabled() && shuffle_.should_emit(now_ms, gesture_.reacting(), false, &shuffle_cmd) &&
      shuffle_cmd != nullptr) {
    commands_->handle(shuffle_cmd, now_ms, false);
  }

  // Shuffle and gesture reactions change the face without the app asking;
  // tell it so its face view follows. App commands land here too, which is
  // harmless: the app already shows what it sent.
  if (commands_->face() != notified_face_) {
    notified_face_ = commands_->face();
    last_face_change_ms_ = now_ms;
    if (ble_.connected()) ble_.notify_status("face=" + notified_face_);
  }

  const bool is_clock_enabled = clock_.enabled();
  const bool is_suspended = is_clock_enabled || menu_.is_open();
  gesture_.set_suspended(is_suspended);

  if (is_clock_enabled != was_clock_enabled_ && !gesture_.calibrating()) {
    display_->clear();
    display_->send_buffer();
    was_clock_enabled_ = is_clock_enabled;
  }

  if (menu_.is_open() != was_menu_open_ && !gesture_.calibrating()) {
    if (menu_.is_open()) {
      power_.set_hold_ms(1000);
    } else {
      power_.set_hold_ms(config_.sleep_hold_ms);
    }
    display_->clear();
    display_->send_buffer();
    clock_.invalidate();
    was_menu_open_ = menu_.is_open();
  }

  if (menu_.is_open()) {
    display_->clear();
    menu_.draw(*display_, is_clock_enabled, now_ms);
    display_->send_buffer();
  } else if (!gesture_.calibrating()) {
    if (is_clock_enabled) {
      clock_.draw(*display_, ble_.connected(), battery_.clock_bars());
    } else {
      eyes_->update(now_ms);
    }
  }
  update_power_saving(now_ms);
}

} // namespace pipo
