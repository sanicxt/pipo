#pragma once
// Host stand-in for the ESP32 u8g2 I2C port (only the type is needed).
typedef struct {
  int unused;
} u8g2_esp32_i2c_ctx_t;
