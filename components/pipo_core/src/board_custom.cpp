// Your own hardware: fill this in when building Pipo on a board that is not
// one of the profiles in boards.cpp. Steps are in README.md ("Custom
// hardware"). In short:
//
//   1. Edit the values below to match your wiring.
//   2. In include/pipo/boards.hpp set kFirstBootBoard = BoardId::kCustom.
//      (If the chip already ran Pipo, also set kForceFirstBootBoard = true
//      for one USB flash, then back to false.)
//   3. idf.py build, then flash over USB.
//
// The values start as a copy of the default board (pipo-v1). Pin numbers are
// ESP32-C3 GPIOs; -1 means "not fitted". Field details are in config.hpp.

#include "pipo/boards.hpp"

namespace pipo {

BoardConfig custom_board() {
    BoardConfig c;

    // OLED (and the IMU, which shares the bus).
    c.display.driver = PanelDriver::kSh1106;  // or PanelDriver::kSsd1306
    c.display.i2c_address = 0x3c;             // 0x3d on some modules
    c.display.sda_pin = 10;
    c.display.scl_pin = 7;

    // No MPU6050/6500 fitted? Set true so gestures get fake data instead.
    c.simulate_imu = false;

    // Touch sensor. kFixed + an RTC pin (GPIO0-5) so it can wake from deep
    // sleep; kOff without one (then BLE always advertises).
    c.touch_mode = TouchMode::kFixed;
    c.touch_pin = 3;
    c.touch_active_level = 1;  // TTP223 default: high while touched

    // PNP switch for the OLED/IMU supply (LOW = on), or -1 if they are
    // powered straight from 3.3 V.
    c.power_rail_pin = 0;
    c.status_led_pin = -1;

    // Passive buzzer (or -1).
    c.buzzer_pin = 4;

    // true = runs from a LiPo (power saving on); false = always on USB.
    c.has_battery = true;
    // Divider from the cell into an ADC1 pin (GPIO0-4); false if none.
    c.has_battery_gauge = true;
    c.battery_adc_pin = 1;
    c.battery_divider_ratio = 2.0f;  // (R_top + R_bottom) / R_bottom
    return c;
}

}  // namespace pipo
