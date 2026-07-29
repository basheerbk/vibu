#pragma once

// MPU-9250 (or MPU-6500 clones) over I2C — no external library.
// Wiring: SDA→D4, SCL→D5, VCC→3V3, GND→GND  (AD0→GND → addr 0x68)

#include <Wire.h>
#include <math.h>

#ifndef VIBU_IMU_SDA
#define VIBU_IMU_SDA D4
#endif

#ifndef VIBU_IMU_SCL
#define VIBU_IMU_SCL D5
#endif

#ifndef VIBU_IMU_ADDR
#define VIBU_IMU_ADDR 0x68
#endif

#define VIBU_IMU_WHO_AM_I     0x75
#define VIBU_IMU_PWR_MGMT_1   0x6B
#define VIBU_IMU_ACCEL_XOUT_H 0x3B
#define VIBU_IMU_GYRO_CONFIG  0x1B
#define VIBU_IMU_ACCEL_CONFIG 0x1C

#define VIBU_IMU_SHAKE_G      1.8f   // peak |a| in g → light shake (surprised)
#define VIBU_IMU_SHAKE_HARD_G 3.2f   // peak |a| in g → hard shake (angry)
#define VIBU_IMU_SHAKE_COOLDOWN_MS 800
#define VIBU_IMU_SAMPLE_MS    40

// Called with the peak |a| (in g) that triggered the shake, so the caller
// can distinguish a light shake from a hard one.
typedef void (*VibuShakeCallback)(float magnitude);

static bool g_imuOk = false;
static uint8_t g_imuWho = 0;
static VibuShakeCallback g_onShake = nullptr;

static float g_ax = 0, g_ay = 0, g_az = 1;
static int8_t g_tiltOx = 0;
static int8_t g_tiltOy = 0;
static uint32_t g_imuLastSampleMs = 0;
static uint32_t g_imuLastShakeMs = 0;

static bool vibuImuWrite(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(VIBU_IMU_ADDR);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

static bool vibuImuRead(uint8_t reg, uint8_t* buf, size_t n) {
  Wire.beginTransmission(VIBU_IMU_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  size_t got = Wire.requestFrom((int)VIBU_IMU_ADDR, (int)n);
  if (got != n) return false;
  for (size_t i = 0; i < n; i++) buf[i] = Wire.read();
  return true;
}

static int16_t vibuImuI16(const uint8_t* p) {
  return (int16_t)((p[0] << 8) | p[1]);
}

inline bool vibuImuOk() { return g_imuOk; }
inline int8_t vibuImuTiltOx() { return g_tiltOx; }
inline int8_t vibuImuTiltOy() { return g_tiltOy; }

inline bool vibuImuBegin(VibuShakeCallback onShake = nullptr) {
  g_onShake = onShake;
  Wire.begin(VIBU_IMU_SDA, VIBU_IMU_SCL);
  Wire.setClock(400000);
  delay(50);

  uint8_t who = 0;
  if (!vibuImuRead(VIBU_IMU_WHO_AM_I, &who, 1)) {
    Serial.println(F("IMU: not found on I2C (check D4/D5 + 3V3)"));
    g_imuOk = false;
    return false;
  }
  g_imuWho = who;
  // 0x71 = MPU9250, 0x70/0x73 = MPU6500 clones often sold as 9250
  if (who != 0x71 && who != 0x70 && who != 0x73 && who != 0x68) {
    Serial.print(F("IMU: unexpected WHO_AM_I=0x"));
    Serial.println(who, HEX);
  }

  // Wake + clock select
  vibuImuWrite(VIBU_IMU_PWR_MGMT_1, 0x00);
  delay(20);
  vibuImuWrite(VIBU_IMU_PWR_MGMT_1, 0x01);
  delay(20);
  vibuImuWrite(VIBU_IMU_ACCEL_CONFIG, 0x00);  // ±2g
  vibuImuWrite(VIBU_IMU_GYRO_CONFIG, 0x00);   // ±250 dps

  g_imuOk = true;
  Serial.print(F("IMU: OK WHO_AM_I=0x"));
  Serial.print(who, HEX);
  Serial.println(F("  SDA=D4 SCL=D5"));
  return true;
}

inline void vibuImuService() {
  if (!g_imuOk) return;

  uint32_t now = millis();
  if (now - g_imuLastSampleMs < VIBU_IMU_SAMPLE_MS) return;
  g_imuLastSampleMs = now;

  uint8_t raw[6];
  if (!vibuImuRead(VIBU_IMU_ACCEL_XOUT_H, raw, 6)) return;

  // ±2g → 16384 LSB/g
  const float ax = vibuImuI16(raw + 0) / 16384.0f;
  const float ay = vibuImuI16(raw + 2) / 16384.0f;
  const float az = vibuImuI16(raw + 4) / 16384.0f;
  g_ax = ax;
  g_ay = ay;
  g_az = az;

  // Tilt → small eye offsets. Deadzone avoids noise flicker when flat.
  int ox = 0;
  int oy = 0;
  if (fabsf(ay) > 0.12f) ox = (int)constrain(lroundf(-ay * 4.0f), -3, 3);
  if (fabsf(ax) > 0.12f) oy = (int)constrain(lroundf(-ax * 3.0f), -2, 2);
  // Hysteresis: only publish when offset actually changes
  if (ox != g_tiltOx || oy != g_tiltOy) {
    g_tiltOx = (int8_t)ox;
    g_tiltOy = (int8_t)oy;
  }

  const float mag = sqrtf(ax * ax + ay * ay + az * az);
  if (mag > VIBU_IMU_SHAKE_G && (now - g_imuLastShakeMs) > VIBU_IMU_SHAKE_COOLDOWN_MS) {
    g_imuLastShakeMs = now;
    Serial.print(mag >= VIBU_IMU_SHAKE_HARD_G ? F("[imu] HARD shake |a|=") : F("[imu] shake |a|="));
    Serial.println(mag, 2);
    if (g_onShake) g_onShake(mag);
  }
}
