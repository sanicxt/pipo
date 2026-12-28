#include "pipo/mpu6050_ahrs_ng.hpp"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace pipo {

namespace {

static const char* kTag = "pipo_imu";

constexpr float kPi = 3.14159265358979323846f;
constexpr float kGscale = (250.0f / 32768.0f) * (kPi / 180.0f);
constexpr float kGToDps = 250.0f / 32768.0f;
constexpr float kAToG = 1.0f / 16384.0f;
constexpr int kCalMaxSpread = 400;  // raw counts, ~3 dps at +/-250 dps full scale
constexpr uint8_t kCalMaxRestarts = 4;

inline int16_t be16(uint8_t hi, uint8_t lo) {
    return static_cast<int16_t>((static_cast<uint16_t>(hi) << 8) | lo);
}

}  // namespace

Mpu6050AhrsNg::Mpu6050AhrsNg(uint8_t addr) : addr_(addr) {}

Mpu6050AhrsNg::~Mpu6050AhrsNg() {
    if (dev_ != nullptr && bus_ != nullptr) {
        i2c_master_bus_rm_device(dev_);
        dev_ = nullptr;
    }
    if (owns_bus_ && bus_ != nullptr) {
        i2c_del_master_bus(bus_);
        bus_ = nullptr;
    }
}

bool Mpu6050AhrsNg::begin(int sda_pin, int scl_pin, uint32_t i2c_clock_hz, i2c_port_num_t i2c_port) {
    port_ = i2c_port;

    if (i2c_master_get_bus_handle(port_, &bus_) != ESP_OK) {
        i2c_master_bus_config_t bus_cfg = {};
        bus_cfg.i2c_port = port_;
        bus_cfg.sda_io_num = static_cast<gpio_num_t>(sda_pin);
        bus_cfg.scl_io_num = static_cast<gpio_num_t>(scl_pin);
        bus_cfg.clk_source = I2C_CLK_SRC_DEFAULT;
        bus_cfg.glitch_ignore_cnt = 7;
        bus_cfg.flags.enable_internal_pullup = true;
        if (i2c_new_master_bus(&bus_cfg, &bus_) != ESP_OK) {
            ESP_LOGW(kTag, "i2c_new_master_bus failed");
            return false;
        }
        owns_bus_ = true;
    }

    // AD0 low gives 0x68; some MPU-6500 boards tie it high (0x69).
    uint8_t whoami = 0xFF;
    if (!attach(addr_, i2c_clock_hz, &whoami) && !attach(addr_ ^ 0x01, i2c_clock_hz, &whoami)) {
        ESP_LOGW(kTag, "WHO_AM_I read failed at 0x%02x and 0x%02x", addr_, addr_ ^ 0x01);
        whoami_read_ok_ = false;
        return false;
    }
    whoami_read_ok_ = true;

    switch (whoami) {
        case 0x68:
        case 0x72: chip_ = ImuChip::kMpu6050; break;
        case 0x70:
        case 0x71:
        case 0x73: chip_ = ImuChip::kMpu6500; break;
        case 0x98: chip_ = ImuChip::kIcm20689; break;
        default: chip_ = ImuChip::kUnknown; break;
    }
    const bool found = chip_ != ImuChip::kUnknown;
    if (!found) {
        ESP_LOGW(kTag, "unexpected WHO_AM_I=0x%02x at 0x%02x", whoami, addr_);
    } else {
        ESP_LOGI(kTag, "%s (WHO_AM_I=0x%02x) at 0x%02x", chip_name(), whoami, addr_);
    }

    write_reg(0x6B, 0x80);  // device reset
    vTaskDelay(pdMS_TO_TICKS(100));
    if (is_6500_family()) {
        write_reg(0x68, 0x07);  // SIGNAL_PATH_RESET: gyro, accel, temp
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    write_reg(0x6B, 0x01);
    vTaskDelay(pdMS_TO_TICKS(100));
    configure();
    vTaskDelay(pdMS_TO_TICKS(50));

    last_us_ = esp_timer_get_time();
    calibrating_ = true;
    cal_restarts_ = 0;
    restart_calibration();
    ahrs_.reset();
    return found;
}

bool Mpu6050AhrsNg::attach(uint8_t addr, uint32_t i2c_clock_hz, uint8_t* whoami) {
    if (dev_ != nullptr) {
        i2c_master_bus_rm_device(dev_);
        dev_ = nullptr;
    }
    i2c_device_config_t dev_cfg = {};
    dev_cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dev_cfg.device_address = addr;
    dev_cfg.scl_speed_hz = i2c_clock_hz;
    if (i2c_master_bus_add_device(bus_, &dev_cfg, &dev_) != ESP_OK) {
        ESP_LOGW(kTag, "i2c_master_bus_add_device failed");
        dev_ = nullptr;
        return false;
    }
    if (read_reg(0x75, whoami) != ESP_OK) {
        i2c_master_bus_rm_device(dev_);
        dev_ = nullptr;
        return false;
    }
    addr_ = addr;
    return true;
}

// Full scale +/-250 dps and +/-2 g, ~94 Hz low-pass, 200 Hz sample rate,
// accel + gyro streamed into the FIFO. The wider filter lets short jolts
// (a knock, a firm pat) through; 200 Hz keeps it under Nyquist.
void Mpu6050AhrsNg::configure() {
    write_reg(0x1B, 0x00);  // GYRO_CONFIG
    write_reg(0x1C, 0x00);  // ACCEL_CONFIG
    write_reg(0x1A, 0x02);  // CONFIG: DLPF 2 (6050: gyro + accel; 6500: gyro only)
    if (is_6500_family()) {
        // The 6500 filters the accelerometer separately and defaults to a
        // 460 Hz bandwidth, which aliases at 200 Hz.
        write_reg(0x1D, 0x02);  // ACCEL_CONFIG2: A_DLPF_CFG 2 (99 Hz)
    }
    write_reg(0x19, static_cast<uint8_t>(1000 / kSampleHz - 1));  // SMPLRT_DIV: 1 kHz / 5
    write_reg(0x23, 0x78);  // FIFO_EN: XG, YG, ZG, ACCEL (12 bytes per sample)
    gyro_on_ = true;
    gyro_ready_us_ = 0;
    reset_fifo();
}

void Mpu6050AhrsNg::reset_fifo() {
    write_reg(0x6A, 0x04);  // USER_CTRL: FIFO_RESET (also stops it)
    write_reg(0x6A, 0x40);  // USER_CTRL: FIFO_EN
    batch_size_ = 0;
}

int Mpu6050AhrsNg::read_fifo() {
    uint8_t reg = 0x72;  // FIFO_COUNT_H, FIFO_COUNT_L
    uint8_t cnt[2] = {};
    if (i2c_master_transmit_receive(dev_, &reg, 1, cnt, sizeof(cnt), 100) != ESP_OK) {
        return -1;
    }
    const int count = (cnt[0] << 8) | cnt[1];
    // Too much means the loop stalled (OTA, a long BLE burst) and the FIFO
    // may have wrapped, which also breaks the framing. Old samples
    // are useless for gestures anyway, so start fresh.
    const int frame = frame_bytes();
    if (count > kMaxBatch * frame || count % frame != 0) {
        reset_fifo();
        return -1;
    }
    if (count == 0) return 0;
    reg = 0x74;  // FIFO_R_W: a burst read keeps popping the FIFO
    if (i2c_master_transmit_receive(dev_, &reg, 1, fifo_buf_, count, 100) != ESP_OK) {
        reset_fifo();
        return -1;
    }
    return count / frame;
}

const char* Mpu6050AhrsNg::chip_name() const {
    switch (chip_) {
        case ImuChip::kMpu6050: return "MPU-6050";
        case ImuChip::kMpu6500: return "MPU-6500";
        case ImuChip::kIcm20689: return "ICM-20689";
        default: return "unknown IMU";
    }
}

esp_err_t Mpu6050AhrsNg::write_reg(uint8_t reg, uint8_t value) {
    uint8_t write_buf[2] = {reg, value};
    return i2c_master_transmit(dev_, write_buf, sizeof(write_buf), 100);
}

esp_err_t Mpu6050AhrsNg::read_reg(uint8_t reg, uint8_t* out) {
    return i2c_master_transmit_receive(dev_, &reg, 1, out, 1, 100);
}

bool Mpu6050AhrsNg::read_sensors() {
    uint8_t reg = 0x3B;
    uint8_t raw[14] = {};
    if (i2c_master_transmit_receive(dev_, &reg, 1, raw, sizeof(raw), 100) != ESP_OK) {
        return false;
    }

    data_.rawAx = be16(raw[0], raw[1]);
    data_.rawAy = be16(raw[2], raw[3]);
    data_.rawAz = be16(raw[4], raw[5]);
    data_.rawTemp = be16(raw[6], raw[7]);
    data_.rawGx = be16(raw[8], raw[9]);
    data_.rawGy = be16(raw[10], raw[11]);
    data_.rawGz = be16(raw[12], raw[13]);
    return true;
}

bool Mpu6050AhrsNg::update() {
    if (calibrating_) {
        // Calibration reads the registers directly; the FIFO is reset once
        // it is done.
        if (!read_sensors()) {
            return false;
        }
        const int16_t g[3] = {data_.rawGx, data_.rawGy, data_.rawGz};
        const int16_t a[3] = {data_.rawAx, data_.rawAy, data_.rawAz};
        for (int i = 0; i < 3; ++i) {
            gsum_[i] += g[i];
            asum_[i] += a[i];
            if (g[i] < gmin_[i]) gmin_[i] = g[i];
            if (g[i] > gmax_[i]) gmax_[i] = g[i];
        }
        cal_count_++;
        if (cal_count_ >= kCalSamples) {
            // A still sensor spreads about +/-30 counts. Much more means the
            // bot was picked up or bumped, and averaging that would leave a
            // permanent drift, so start over (a few times, then accept).
            int spread = 0;
            for (int i = 0; i < 3; ++i) spread = std::max(spread, gmax_[i] - gmin_[i]);
            if (spread > kCalMaxSpread && cal_restarts_ < kCalMaxRestarts) {
                ++cal_restarts_;
                ESP_LOGW(kTag, "gyro moved during calibration (spread %d), restarting %u/%u",
                         spread, cal_restarts_, kCalMaxRestarts);
                restart_calibration();
                return false;
            }
            calibrating_ = false;
            g_off_[0] = static_cast<float>(gsum_[0]) / kCalSamples;
            g_off_[1] = static_cast<float>(gsum_[1]) / kCalSamples;
            g_off_[2] = static_cast<float>(gsum_[2]) / kCalSamples;
            set_mount_from_gravity((static_cast<float>(asum_[0]) / kCalSamples - a_cal_[0]) * a_cal_[3],
                                   (static_cast<float>(asum_[1]) / kCalSamples - a_cal_[1]) * a_cal_[4],
                                   (static_cast<float>(asum_[2]) / kCalSamples - a_cal_[2]) * a_cal_[5]);
            // Restart the filter in the new frame so it does not swing over.
            ahrs_.reset();
            last_us_ = esp_timer_get_time();
            reset_fifo();
        }
        return false;
    }

    if (gyro_ready_us_ != 0 && esp_timer_get_time() >= gyro_ready_us_) {
        gyro_ready_us_ = 0;
        write_reg(0x6B, 0x01);  // back to the gyro's PLL, a steadier clock
    }
    batch_size_ = 0;
    const int frame = frame_bytes();
    const int n = read_fifo();
    if (n > 0) {
        for (int i = 0; i < n; ++i) {
            const uint8_t* p = fifo_buf_ + i * frame;
            int16_t raw[6] = {};
            for (int k = 0; k < frame / 2; ++k) raw[k] = be16(p[2 * k], p[2 * k + 1]);
            process_sample(raw, static_cast<float>(kSamplePeriodMs) * 1.0e-3f);
        }
        // The Euler angles cost three soft-float trig calls; once per frame
        // is enough for tilt, so every sample of the batch shares them.
        compute_euler();
        for (int i = 0; i < batch_size_; ++i) {
            batch_[i].pitch = data_.pitch;
            batch_[i].roll = data_.roll;
        }
        last_us_ = esp_timer_get_time();
        return true;
    }

    // Empty FIFO (read again within 5 ms) or a reset one: use the live
    // registers so callers still get a current sample.
    if (!read_sensors()) {
        return false;
    }
    switch (chip_) {
        case ImuChip::kMpu6500: data_.tempC = static_cast<float>(data_.rawTemp) / 333.87f + 21.0f; break;
        case ImuChip::kIcm20689: data_.tempC = static_cast<float>(data_.rawTemp) / 326.8f + 25.0f; break;
        default: data_.tempC = static_cast<float>(data_.rawTemp) / 340.0f + 36.53f; break;
    }
    const int64_t now_us = esp_timer_get_time();
    const float dt = static_cast<float>(now_us - last_us_) * 1.0e-6f;
    last_us_ = now_us;
    const int16_t raw[6] = {data_.rawAx, data_.rawAy, data_.rawAz, data_.rawGx, data_.rawGy, data_.rawGz};
    process_sample(raw, dt);
    compute_euler();
    batch_[0].pitch = data_.pitch;
    batch_[0].roll = data_.roll;
    return true;
}

// raw: accel x, y, z then gyro x, y, z, chip axes.
void Mpu6050AhrsNg::process_sample(const int16_t raw[6], float dt) {
    data_.rawAx = raw[0];
    data_.rawAy = raw[1];
    data_.rawAz = raw[2];
    data_.rawGx = raw[3];
    data_.rawGy = raw[4];
    data_.rawGz = raw[5];

    const float* m = mount_;
    const float sax = (static_cast<float>(raw[0]) - a_cal_[0]) * a_cal_[3];
    const float say = (static_cast<float>(raw[1]) - a_cal_[1]) * a_cal_[4];
    const float saz = (static_cast<float>(raw[2]) - a_cal_[2]) * a_cal_[5];
    const float ax = m[0] * sax + m[1] * say + m[2] * saz;
    const float ay = m[3] * sax + m[4] * say + m[5] * saz;
    const float az = m[6] * sax + m[7] * say + m[8] * saz;

    data_.axG = ax * kAToG;
    data_.ayG = ay * kAToG;
    data_.azG = az * kAToG;

    // Off or spinning up, the gyro reads nonsense. Its last resting reading
    // (bias included) says "not turning" in the classifier's own terms.
    const bool gyro_valid = gyro_on_ && gyro_ready_us_ == 0;
    float gyro[3];
    for (int i = 0; i < 3; ++i) {
        if (gyro_valid) gyro_rest_[i] += 0.02f * (static_cast<float>(raw[3 + i]) - gyro_rest_[i]);
        gyro[i] = (gyro_valid ? static_cast<float>(raw[3 + i]) : gyro_rest_[i]) - g_off_[i];
    }
    const float sgx = gyro[0], sgy = gyro[1], sgz = gyro[2];
    const float rgx = m[0] * sgx + m[1] * sgy + m[2] * sgz;
    const float rgy = m[3] * sgx + m[4] * sgy + m[5] * sgz;
    const float rgz = m[6] * sgx + m[7] * sgy + m[8] * sgz;

    data_.gxDps = rgx * kGToDps;
    data_.gyDps = rgy * kGToDps;
    data_.gzDps = rgz * kGToDps;

    ahrs_.update(ax, ay, az, rgx * kGscale, rgy * kGscale, rgz * kGscale, dt);

    if (batch_size_ < kMaxBatch) {
        ImuFrame& f = batch_[batch_size_++];
        f.ax = data_.axG;
        f.ay = data_.ayG;
        f.az = data_.azG;
        f.gx = data_.gxDps;
        f.gy = data_.gyDps;
        f.gz = data_.gzDps;
    }
}

void Mpu6050AhrsNg::restart_calibration() {
    cal_count_ = 0;
    for (int i = 0; i < 3; ++i) {
        gsum_[i] = 0;
        asum_[i] = 0;
        gmin_[i] = INT16_MAX;
        gmax_[i] = INT16_MIN;
    }
}

// Smallest rotation taking the resting gravity vector onto +Z (Rodrigues),
// so pitch and roll read zero in the pose the bot was calibrated in.
void Mpu6050AhrsNg::set_mount_from_gravity(float gx, float gy, float gz) {
    static const float kIdentity[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    const float n = std::sqrt(gx * gx + gy * gy + gz * gz);
    if (n < 0.5f / kAToG || n > 1.5f / kAToG) {
        // Not ~1 g: the bot was moving or the accelerometer is off. Keep the
        // chip axes rather than level to a bogus vector.
        std::memcpy(mount_, kIdentity, sizeof(mount_));
        ESP_LOGW(kTag, "rest gravity %.2f g, keeping chip orientation", n * kAToG);
        return;
    }
    const float ux = gx / n, uy = gy / n, c = gz / n;
    if (c < -0.999f) {
        // Upside down: half turn about X.
        const float flip[9] = {1, 0, 0, 0, -1, 0, 0, 0, -1};
        std::memcpy(mount_, flip, sizeof(mount_));
    } else {
        // v = u x z = (uy, -ux, 0); R = I + [v]x + [v]x^2 / (1 + c).
        const float k = 1.0f / (1.0f + c);
        mount_[0] = 1.0f - ux * ux * k;
        mount_[1] = -ux * uy * k;
        mount_[2] = -ux;
        mount_[3] = -ux * uy * k;
        mount_[4] = 1.0f - uy * uy * k;
        mount_[5] = -uy;
        mount_[6] = ux;
        mount_[7] = uy;
        mount_[8] = c;
    }
    const float tilt = std::acos(std::max(-1.0f, std::min(1.0f, c))) * 180.0f / kPi;
    ESP_LOGI(kTag, "resting pose is %.0f deg off the chip's Z axis, using it as level", tilt);
}

void Mpu6050AhrsNg::set_accel_cal(float off_x, float off_y, float off_z, float sc_x, float sc_y, float sc_z) {
    a_cal_[0] = off_x;
    a_cal_[1] = off_y;
    a_cal_[2] = off_z;
    a_cal_[3] = sc_x;
    a_cal_[4] = sc_y;
    a_cal_[5] = sc_z;
}

void Mpu6050AhrsNg::set_gyro_offsets(float off_x, float off_y, float off_z) {
    g_off_[0] = off_x;
    g_off_[1] = off_y;
    g_off_[2] = off_z;
    calibrating_ = false;
    cal_count_ = kCalSamples;
}

void Mpu6050AhrsNg::sleep() {
    wake_started_us_ = 0;
    write_reg(0x6B, 0x41);
}

void Mpu6050AhrsNg::wake() {
    write_reg(0x6B, 0x01);
    wake_started_us_ = esp_timer_get_time();
}

bool Mpu6050AhrsNg::finish_wake() {
    if (wake_started_us_ == 0) return true;
    if (esp_timer_get_time() - wake_started_us_ < 100000) return false;
    wake_started_us_ = 0;
    write_reg(0x6C, 0x00);  // PWR_MGMT_2: all axes on
    configure();
    last_us_ = esp_timer_get_time();
    return true;
}

// The order matters: the gyro's PLL can't clock the chip while the gyro is
// off or starting (Linux's inv_mpu6050 driver does the same).
void Mpu6050AhrsNg::set_gyro(bool on) {
    if (on == gyro_on_ || calibrating_) return;
    if (on) {
        write_reg(0x6C, 0x00);  // PWR_MGMT_2: all axes on
        write_reg(0x23, 0x78);  // FIFO_EN: gyro + accel
        gyro_ready_us_ = esp_timer_get_time() + (is_6500_family() ? 35000 : 60000);
    } else {
        write_reg(0x6B, 0x00);  // PWR_MGMT_1: internal clock
        write_reg(0x6C, 0x07);  // PWR_MGMT_2: gyro axes in standby
        write_reg(0x23, 0x08);  // FIFO_EN: accel only (6 bytes per sample)
        gyro_ready_us_ = 0;
    }
    gyro_on_ = on;
    reset_fifo();
}

void Mpu6050AhrsNg::doze() {
    wake_started_us_ = 0;
    write_reg(0x23, 0x00);  // nothing into the FIFO
    write_reg(0x6A, 0x00);
    low_power_accel_only(2);
    doze_started_us_ = esp_timer_get_time();
    doze_primed_ = false;
    doze_hits_ = 0;
}

bool Mpu6050AhrsNg::doze_moved() {
    // The first readings are still from before the switch.
    if (esp_timer_get_time() - doze_started_us_ < 300000) return false;
    uint8_t reg = 0x3B;
    uint8_t raw[6] = {};
    if (i2c_master_transmit_receive(dev_, &reg, 1, raw, sizeof(raw), 20) != ESP_OK) return false;
    float off = 0.0f;
    for (int i = 0; i < 3; ++i) {
        const float a = static_cast<float>(be16(raw[2 * i], raw[2 * i + 1])) * kAToG;
        if (!doze_primed_) doze_ref_[i] = a;
        const float d = a - doze_ref_[i];
        doze_ref_[i] += 0.02f * d;
        off += d * d;
    }
    doze_primed_ = true;
    // Several reads in a row: a hand on Pipo, not a door slamming.
    doze_hits_ = off > 0.12f * 0.12f ? doze_hits_ + 1 : 0;
    return doze_hits_ >= 3;
}

// Accelerometer-only duty cycling. wake_freq 0..3 picks about 1.25, 5, 20
// or 40 Hz.
void Mpu6050AhrsNg::low_power_accel_only(uint8_t wake_freq) {
    wake_freq &= 0x03U;
    if (is_6500_family()) {
        // The 6500 sets the cycle rate in LP_ACCEL_ODR and needs the accel
        // filter bypassed (ACCEL_FCHOICE_B) for low-power mode.
        static const uint8_t kOdr[4] = {2, 4, 6, 7};  // 0.98, 3.91, 15.63, 31.25 Hz
        write_reg(0x1D, 0x08);
        write_reg(0x1E, kOdr[wake_freq]);
        write_reg(0x6C, 0x07);  // gyro standby
        write_reg(0x6B, 0x28);  // CYCLE, temp sensor off
        return;
    }
    write_reg(0x6B, 0x28);
    write_reg(0x6C, static_cast<uint8_t>((wake_freq << 6) | 0x07U));
}

void Mpu6050AhrsNg::compute_euler() {
    ahrs_.euler(&data_.roll, &data_.pitch, &data_.yaw);
}

}  // namespace pipo
