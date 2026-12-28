#pragma once

#include <cstdint>

#include "driver/i2c_master.h"
#include "pipo/mahony_filter.hpp"

namespace pipo {

struct Mpu6050Data {
    int16_t rawAx = 0;
    int16_t rawAy = 0;
    int16_t rawAz = 0;
    int16_t rawGx = 0;
    int16_t rawGy = 0;
    int16_t rawGz = 0;
    int16_t rawTemp = 0;

    float tempC = 0.0f;
    float axG = 0.0f;
    float ayG = 0.0f;
    float azG = 0.0f;
    float gxDps = 0.0f;
    float gyDps = 0.0f;
    float gzDps = 0.0f;
    float yaw = 0.0f;
    float pitch = 0.0f;
    float roll = 0.0f;
};

// One sample in the mount frame (z up at rest), with the orientation after it.
struct ImuFrame {
    float ax = 0.0f, ay = 0.0f, az = 1.0f;  // g
    float gx = 0.0f, gy = 0.0f, gz = 0.0f;  // deg/s
    float pitch = 0.0f, roll = 0.0f;        // deg
};

// Register-compatible InvenSense IMUs this driver handles. They share the
// sensor data layout (0x3B..0x48) and scales, but the 6500 family moved the
// accelerometer filter and low-power settings to new registers and uses a
// different temperature formula.
enum class ImuChip : uint8_t {
    kUnknown,
    kMpu6050,  // WHO_AM_I 0x68 / 0x72
    kMpu6500,  // MPU-6500 0x70, MPU-9250 0x71, MPU-9255 0x73
    kIcm20689, // 0x98
};

class Mpu6050AhrsNg {
  public:
    explicit Mpu6050AhrsNg(uint8_t addr = 0x68);
    ~Mpu6050AhrsNg();

    bool begin(int sda_pin, int scl_pin, uint32_t i2c_clock_hz = 400000, i2c_port_num_t i2c_port = I2C_NUM_0);
    // Drains the FIFO: every sample since the last call goes through the
    // filter and into batch(). data() holds the newest one.
    bool update();

    // The sensor samples at kSampleHz into its FIFO, so short jolts (a knock
    // is 10-20 ms) are seen even though update() runs once per 33 ms frame.
    static constexpr int kSampleHz = 200;
    static constexpr int kSamplePeriodMs = 1000 / kSampleHz;
    static constexpr int kMaxBatch = 32;  // 160 ms; more than that is stale
    int batch_size() const { return batch_size_; }
    const ImuFrame& batch(int i) const { return batch_[i]; }

    const Mpu6050Data& data() const { return data_; }
    bool is_calibrated() const { return !calibrating_; }
    // Gyro bias is averaged over this many samples while the bot sits still.
    static constexpr uint16_t kCalSamples = 500;
    uint16_t calibration_progress() const { return cal_count_; }
    bool whoami_read_ok() const { return whoami_read_ok_; }
    ImuChip chip() const { return chip_; }
    const char* chip_name() const;
    uint8_t address() const { return addr_; }

    void set_filter_gains(float kp, float ki) { ahrs_.kp = kp; ahrs_.ki = ki; }
    void set_accel_cal(float off_x, float off_y, float off_z, float sc_x, float sc_y, float sc_z);
    void set_gyro_offsets(float off_x, float off_y, float off_z);

    void sleep();
    // The chip needs 100 ms after wake(); don't read it until finish_wake()
    // returns true.
    void wake();
    bool finish_wake();

    // Gyro off, accelerometer still at full rate through the FIFO; both chip
    // families do this the same way. Samples then carry the gyro's last
    // resting reading, also while it spins up again.
    void set_gyro(bool on);
    bool gyro_on() const { return gyro_on_; }

    // Lowest power that still notices being picked up: the accelerometer
    // alone, about 20 times a second. Too slow for gestures. wake() ends it.
    void doze();
    // While dozing: true once Pipo has clearly been tilted or moved.
    bool doze_moved();

  private:
    void low_power_accel_only(uint8_t wake_freq);
    int frame_bytes() const { return gyro_on_ ? 12 : 6; }
    esp_err_t write_reg(uint8_t reg, uint8_t value);
    bool attach(uint8_t addr, uint32_t i2c_clock_hz, uint8_t* whoami);
    void configure();
    void restart_calibration();
    void set_mount_from_gravity(float gx, float gy, float gz);
    bool is_6500_family() const { return chip_ == ImuChip::kMpu6500 || chip_ == ImuChip::kIcm20689; }
    esp_err_t read_reg(uint8_t reg, uint8_t* out);
    bool read_sensors();
    // Returns the number of samples read into fifo_buf_, 0 when empty, -1 on
    // an I2C error or after resetting an overflowed FIFO.
    int read_fifo();
    void reset_fifo();
    void process_sample(const int16_t raw[6], float dt);
    void compute_euler();

    uint8_t addr_ = 0x68;
    bool owns_bus_ = false;
    i2c_master_bus_handle_t bus_ = nullptr;
    i2c_master_dev_handle_t dev_ = nullptr;
    i2c_port_num_t port_ = I2C_NUM_0;

    bool calibrating_ = true;
    int16_t gmin_[3] = {};
    int16_t gmax_[3] = {};
    uint8_t cal_restarts_ = 0;
    bool whoami_read_ok_ = false;
    ImuChip chip_ = ImuChip::kUnknown;
    uint16_t cal_count_ = 0;
    int64_t last_us_ = 0;
    int64_t wake_started_us_ = 0;
    bool gyro_on_ = true;
    int64_t gyro_ready_us_ = 0;     // spinning up until then, 0 = steady
    float gyro_rest_[3] = {};       // raw, smoothed: stands in while it is off
    int64_t doze_started_us_ = 0;
    bool doze_primed_ = false;
    uint8_t doze_hits_ = 0;
    float doze_ref_[3] = {};
    int32_t gsum_[3] = {0, 0, 0};
    int32_t asum_[3] = {0, 0, 0};
    // Rotates sensor axes so the pose seen during calibration reads as level
    // (gravity on +Z): tilt is measured from how the bot sits, not from how
    // the chip happens to be soldered.
    float mount_[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    float g_off_[3] = {0.0f, 0.0f, 0.0f};
    float a_cal_[6] = {0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f};

    MahonyFilter ahrs_{};

    Mpu6050Data data_{};
    ImuFrame batch_[kMaxBatch] = {};
    int batch_size_ = 0;
    uint8_t fifo_buf_[kMaxBatch * 12] = {};
};

}  // namespace pipo
