#pragma once

#include <cstdint>

// Description of one hardware version.
//
// Everything here is a physical property of the board: which parts are
// fitted and which GPIO they are wired to. The defaults below are only a
// starting point; each real board is a profile in boards.cpp, and the device
// picks its own profile at boot (see boards.hpp). None of it can be changed
// over BLE. The values are reported read-only in `hw:status` and in the
// "hardware.props" part of the sync JSON.
//
// Pin numbers are ESP32-C3 GPIO numbers. -1 means "not fitted".

namespace pipo {

// OLED controller chip. Both are 128x64 mono; the SH1106 has a 132-column
// RAM, so the wrong choice shows a 2 px shift or garbage on the right edge.
enum class PanelDriver : uint8_t {
    kSh1106,
    kSsd1306,
};

// The OLED and the IMU share this I2C bus.
struct DisplayPanel {
    PanelDriver driver = PanelDriver::kSh1106;
    uint8_t i2c_address = 0x3c;  // 0x3C, or 0x3D with the address jumper moved
    int width = 128;
    int height = 64;
    int i2c_port = 0;
    int sda_pin = 10;
    int scl_pin = 7;
};

// How the touch sensor is found.
enum class TouchMode : uint8_t {
    kOff,     // no touch sensor fitted
    kFixed,   // sensor wired to touch_pin
    kDetect,  // unknown wiring: at boot, scan the free GPIOs for a held touch
};

struct BoardConfig {
    // Profile name, filled in at boot from boards.cpp.
    const char* board_name = "custom";

    DisplayPanel display{};

    // Feed the gesture engine fake IMU data; for bench testing without an MPU.
    bool simulate_imu = false;

    // --- Touch sensor (TTP223-style module, also the deep-sleep wake source) ---
    TouchMode touch_mode = TouchMode::kFixed;
    // Must be an RTC pin (GPIO0-5) to wake from deep sleep. 255 = none; the
    // firmware also sets 255 when touch_mode is not kFixed.
    uint8_t touch_pin = 3;
    // Level the module drives while touched (1 = active high).
    uint8_t touch_active_level = 1;
    // Default long-press time before the bot goes to sleep. This one is a
    // behaviour setting, so BLE `s:td=` may override it (NVS "touch_ms").
    uint32_t sleep_hold_ms = 3000;

    // --- Power ---
    // Base of the PNP transistor that switches the OLED/IMU rail: LOW = on.
    // Driven HIGH and held before deep sleep so the peripherals draw nothing.
    int power_rail_pin = 0;
    // Optional status LED, driven HIGH (off) and held during deep sleep.
    int status_led_pin = -1;

    // --- Buzzer ---
    int buzzer_pin = -1;

    // --- Battery ---
    // The board runs from a LiPo cell. This turns on power saving: CPU capped
    // at 80 MHz with automatic light sleep between frames, and BLE
    // advertising stops when the BLE window closes (touch reopens it).
    // false = USB powered: full 160 MHz, no light sleep, always discoverable.
    bool has_battery = true;

    // --- Battery gauge (only used when has_battery) ---
    // A resistor divider from the cell into an ADC pin, for the charge level.
    // A battery without this divider just has no level readout.
    bool has_battery_gauge = true;
    // Divider midpoint. Must be an ADC1 pin (GPIO0-4); ADC2 gives no
    // readings while BLE is running.
    int battery_adc_pin = 1;
    // Cell voltage / pin voltage. 2.0 for two equal resistors (2 x 220k).
    float battery_divider_ratio = 2.0f;
    // Draw the charge level in the clock screen's top row.
    bool show_battery_on_clock = true;
};

}  // namespace pipo
