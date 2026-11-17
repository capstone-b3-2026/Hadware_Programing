#pragma once
#include <Wire.h>
#include <string.h>
#include "real_protocol.h"
#include "real_battery_math.h"
#include "ina219_config.h"

namespace RealBattery {
// 16V bus range, +/-320mV shunt, 12-bit bus + 128 shunt averages (~69ms total).
// Trigger mode avoids repeatedly treating a frozen continuous register as fresh.
// No INA current/calibration register dependency: I = signed shunt voltage / R.
class Ina219 {
 public:
  explicit Ina219(TwoWire &wire) : bus_(wire) {}
  void begin(uint32_t now) { nextAt_ = now; waiting_ = false; configured_ = false; }
  bool poll(uint32_t now) {
    if (!RealProtocol::due(now, nextAt_)) return false;
    if (!waiting_) {
      if (!configured_) {
        bus_.beginTransmission(REAL_INA219_ADDRESS);
        if (bus_.endTransmission() != 0) return fail(RealProtocol::GaugeState::NoDevice, now);
      }
      if (!write(CONFIG, TRIGGER_CONFIG)) return fail(RealProtocol::GaugeState::IoError, now);
      configured_ = true; waiting_ = true; startedAt_ = now; nextAt_ = now + 70;
      return false;
    }
    uint16_t config, bus, shunt;
    if (!read(CONFIG, config) || !read(BUS, bus)) return fail(RealProtocol::GaugeState::IoError, now);
    if (config != TRIGGER_CONFIG) return fail(RealProtocol::GaugeState::Invalid, now);
    if (!(bus & 2)) {
      if (now - startedAt_ >= 150) return fail(RealProtocol::GaugeState::Stale, now);
      nextAt_ = now + 5; return false;
    }
    if (!read(SHUNT, shunt)) return fail(RealProtocol::GaugeState::IoError, now);
    const int32_t signedShunt = shunt >= 0x8000 ? static_cast<int32_t>(shunt) - 65536 : shunt;
    const float shuntMv = signedShunt * 0.01f;
    const float batteryMv = (bus >> 3) * 4.0f + shuntMv; // VIN+ battery side, not load-side VIN-
    if ((bus & 1) || signedShunt <= -32000 || signedShunt >= 32000 ||
        batteryMv < 2500 || batteryMv > 4500)
      return fail(RealProtocol::GaugeState::Invalid, now);
    millivolts = batteryMv;
    currentMa = REAL_INA219_CURRENT_SIGN *
        (shuntMv / REAL_INA219_SHUNT_OHMS - REAL_INA219_CURRENT_OFFSET_MA);
    sampledAt = now; state = RealProtocol::GaugeState::Ok;
    waiting_ = false; nextAt_ = startedAt_ + 100; // 10Hz cooperative sampling, not delay(100)
    return true;
  }
  RealProtocol::GaugeState state = RealProtocol::GaugeState::WarmingUp;
  float millivolts = 0, currentMa = 0;
  uint32_t sampledAt = 0;
 private:
  static constexpr uint8_t CONFIG = 0, SHUNT = 1, BUS = 2;
  static constexpr uint16_t TRIGGER_CONFIG = 0x19fb;
  TwoWire &bus_;
  bool waiting_ = false, configured_ = false;
  uint32_t nextAt_ = 0, startedAt_ = 0;
  bool fail(RealProtocol::GaugeState error, uint32_t now) {
    state = error; millivolts = currentMa = 0;
    configured_ = waiting_ = false; nextAt_ = now + 10000;
    return true;
  }
  bool write(uint8_t reg, uint16_t value) {
    bus_.beginTransmission(REAL_INA219_ADDRESS);
    bus_.write(reg); bus_.write(static_cast<uint8_t>(value >> 8)); bus_.write(static_cast<uint8_t>(value));
    return bus_.endTransmission() == 0;
  }
  bool read(uint8_t reg, uint16_t &value) {
    bus_.beginTransmission(REAL_INA219_ADDRESS); bus_.write(reg);
    if (bus_.endTransmission(false) != 0 || bus_.requestFrom(
        static_cast<uint8_t>(REAL_INA219_ADDRESS), static_cast<uint8_t>(2)) != 2) return false;
    const int hi = bus_.read(), lo = bus_.read();
    if (hi < 0 || lo < 0) return false;
    value = static_cast<uint16_t>((hi << 8) | lo); return true;
  }
};

class Monitor {
 public:
  explicit Monitor(TwoWire &wire) : sensor(wire), estimate(REAL_INA219_CAPACITY_MAH,
      REAL_INA219_CHARGE_EFFICIENCY) {}
  void begin(uint32_t now, const char *role) {
    role_ = role; sensor.begin(now);
    Serial.printf("INA219 %s addr=0x%02X shunt=%.4fohm capacity=%.1fmAh; positive=DISCHARGE\n",
        role_, REAL_INA219_ADDRESS, static_cast<double>(REAL_INA219_SHUNT_OHMS),
        static_cast<double>(REAL_INA219_CAPACITY_MAH));
    Serial.println("Battery percent ESTIMATED. BAT HELP for commands. No SOC restored across power-off.");
#if REAL_BATTERY_NCR18650B_REFERENCE
    Serial.println("BAT_CURVE_REFERENCE: NCR18650B 25C/0.2C graph estimate; Hippo unverified, not hardware cutoff.");
#endif
  }
  void poll(uint32_t now) {
    const bool changed = sensor.poll(now);
    if (changed) {
      if (sensor.state == RealProtocol::GaugeState::Ok) estimate.sample(now, sensor.millivolts, sensor.currentMa);
      else estimate.invalidate();
    }
    commands(now);
    const auto currentState = state(now);
    const auto currentMethod = estimate.method(now);
    if (currentState != loggedState_ || currentMethod != loggedMethod_ || RealProtocol::due(now, nextLog_)) {
      loggedState_ = currentState; loggedMethod_ = currentMethod;
      nextLog_ = now + 5000;
      log(now);
    }
  }
  RealProtocol::GaugeState state(uint32_t now) const {
    return sensor.state == RealProtocol::GaugeState::Ok && !estimate.fresh(now) ?
        RealProtocol::GaugeState::Stale : sensor.state;
  }
  uint8_t percent(uint32_t now) const {
    return state(now) == RealProtocol::GaugeState::Ok ? estimate.percent(now) : RealProtocol::UNKNOWN_BATTERY;
  }
  RealProtocol::RelayBatteryData payload(uint32_t now) const {
    RealProtocol::RelayBatteryData data{};
    data.state = state(now);
    data.sampleAgeMs = sensor.state == RealProtocol::GaugeState::Ok ? now - sensor.sampledAt : UINT32_MAX;
    if (data.state == RealProtocol::GaugeState::Ok) data.millivolts = static_cast<uint16_t>(lroundf(sensor.millivolts));
    return data;
  }
  Ina219 sensor;
  Estimate estimate;
 private:
  const char *role_ = "?";
  uint32_t nextLog_ = 0;
  RealProtocol::GaugeState loggedState_ = RealProtocol::GaugeState::Unknown;
  Method loggedMethod_ = Method::Unknown;
  char command_[32]{};
  uint8_t used_ = 0;
  bool tooLong_ = false;
  void commands(uint32_t now) {
    for (int budget = 16; budget-- && Serial.available();) {
      const int c = Serial.read();
      if (c == '\r' || c == '\n') {
        if (tooLong_) Serial.println("BAT_COMMAND_TOO_LONG");
        else if (used_) {
          command_[used_] = 0;
          if (!strcmp(command_, "BAT FULL")) {
            if (state(now) == RealProtocol::GaugeState::Ok && estimate.markFull(now))
              Serial.println("BAT_FULL_ACCEPTED: session counter anchored at operator-confirmed FULL");
            else Serial.println("BAT_FULL_REJECTED: set measured capacity, fresh sensor, 4.10..4.25V required");
          } else if (!strcmp(command_, "BAT RESET")) {
            estimate.reset(); Serial.println("BAT_RESET: next sample returns to VOLTAGE_ESTIMATE");
          } else if (!strcmp(command_, "BAT HELP")) {
            Serial.println("BAT FULL: only after verified full charge + configured capacity; BAT RESET: clear session anchor");
          } else Serial.println("BAT_UNKNOWN_COMMAND: BAT HELP");
        }
        used_ = 0; tooLong_ = false;
      } else if (!tooLong_ && c >= 32 && c < 127) {
        if (used_ + 1 < sizeof(command_)) command_[used_++] = static_cast<char>(c);
        else tooLong_ = true;
      }
    }
  }
  void log(uint32_t now) const {
    if (state(now) != RealProtocol::GaugeState::Ok) {
      Serial.printf("BAT_INA219,%s,%s,-,-,-,UNKNOWN\n", role_, RealProtocol::gaugeStateName(state(now)));
      return;
    }
    Serial.printf("BAT_INA219,%s,OK,%.3f,%.2f,%u,%s,used_mAh=%.4f,charged_mAh=%.4f\n",
        role_, sensor.millivolts / 1000.0, static_cast<double>(sensor.currentMa), percent(now),
        methodName(estimate.method(now)), static_cast<double>(estimate.dischargedMah),
        static_cast<double>(estimate.chargedMah));
  }
};
}  // namespace RealBattery
