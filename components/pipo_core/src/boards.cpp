#include "pipo/boards.hpp"

namespace pipo {

namespace {

BoardConfig pipo_v0() {
    BoardConfig c;
    c.display.driver = PanelDriver::kSh1106;
    c.touch_mode = TouchMode::kDetect;
    c.touch_pin = 255;
    c.power_rail_pin = 1;
    c.buzzer_pin = -1;
    c.has_battery = true;
    c.has_battery_gauge = false;
    return c;
}

// The default board:
//   OLED + IMU     SDA GPIO10, SCL GPIO7, VCC from the PNP rail
//   PNP high side  base via 10k from GPIO0 (LOW = OLED/IMU on)
//   touch          GPIO3, VCC on the unswitched 3.3 V
//   buzzer         GPIO4 to GND (passive)
//   LiPo           into the 5V pin, 220k/220k divider to GPIO1
BoardConfig pipo_v1() {
    BoardConfig c;
    c.display.driver = PanelDriver::kSh1106;
    c.touch_mode = TouchMode::kFixed;
    c.touch_pin = 3;
    c.power_rail_pin = 0;
    c.buzzer_pin = 4;
    c.has_battery = true;
    c.has_battery_gauge = true;
    c.battery_adc_pin = 1;
    c.battery_divider_ratio = 2.0f;
    return c;
}

// The original Leor, before the Pipo boards:
//   OLED + IMU     SDA GPIO10, SCL GPIO7, VCC from the rail
//   power rail     GPIO1 (LOW = OLED/IMU on)
//   touch          GPIO0, active high (also the deep-sleep wake pin)
//   buzzer         GPIO3
//   no battery divider
BoardConfig leor_legacy() {
    BoardConfig c;
    c.display.driver = PanelDriver::kSh1106;
    c.touch_mode = TouchMode::kFixed;
    c.touch_pin = 0;
    c.touch_active_level = 1;
    c.power_rail_pin = 1;
    c.buzzer_pin = 3;
    c.has_battery = true;
    c.has_battery_gauge = false;
    return c;
}

const BoardProfile kBoards[] = {
    {BoardId::kPipoV0, "pipo-v0", pipo_v0()},
    {BoardId::kPipoV1, "pipo-v1", pipo_v1()},
    {BoardId::kLeorLegacy, "leor-legacy", leor_legacy()},
    {BoardId::kCustom, "custom", custom_board()},
};

}  // namespace

const BoardProfile* find_board(BoardId id) {
    for (const BoardProfile& b : kBoards) {
        if (b.id == id) return &b;
    }
    return nullptr;
}

BoardConfig safe_mode_config() {
    BoardConfig c;
    c.display.sda_pin = -1;  // no I2C: the display and IMU pins are unknown
    c.display.scl_pin = -1;
    c.simulate_imu = true;
    c.touch_mode = TouchMode::kOff;
    c.touch_pin = 255;
    c.power_rail_pin = -1;
    c.status_led_pin = -1;
    c.buzzer_pin = -1;
    c.has_battery = true;  // stay frugal on unknown hardware
    c.has_battery_gauge = false;
    return c;
}

}  // namespace pipo
