#pragma once
#include <Wire.h>
#include <string.h>
#include "real_protocol.h"
#include "real_battery_math.h"
#include "ina219_config.h"
#ifndef REAL_BATTERY_FLASH_LOG
#define REAL_BATTERY_FLASH_LOG 0
#endif
#if REAL_BATTERY_FLASH_LOG
#include "battery_log_flash.h"
#endif

namespace RealBattery {
// 16V bus range, +/-320mV shunt, 12-bit bus + 128 shunt averages (~69ms total).
// Trigger mode avoids repeatedly treating a frozen continuous register as fresh.
// No INA current/calibration register dependency: I = signed shunt voltage / R.
class Ina219 {
 public:
  explicit Ina219(TwoWire &wire, uint8_t address = REAL_INA219_ADDRESS,
                  float shuntOhms = REAL_INA219_SHUNT_OHMS,
                  float currentOffset = REAL_INA219_CURRENT_OFFSET_MA,
                  int currentSign = REAL_INA219_CURRENT_SIGN,
                  float minMv = 2500, float maxMv = 4500)
      : bus_(wire), address_(address), shuntOhms_(shuntOhms), currentOffset_(currentOffset),
        currentSign_(currentSign), minMv_(minMv), maxMv_(maxMv) {}
  void begin(uint32_t now) { nextAt_ = now; waiting_ = false; configured_ = false; }
  bool poll(uint32_t now) {
    if (!RealProtocol::due(now, nextAt_)) return false;
    if (!waiting_) {
      if (!configured_) {
        bus_.beginTransmission(address_);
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
        batteryMv < minMv_ || batteryMv > maxMv_)
      return fail(RealProtocol::GaugeState::Invalid, now);
    millivolts = batteryMv;
    currentMa = currentSign_ * (shuntMv / shuntOhms_ - currentOffset_);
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
  const uint8_t address_;
  const float shuntOhms_, currentOffset_;
  const int currentSign_;
  const float minMv_, maxMv_;
  bool waiting_ = false, configured_ = false;
  uint32_t nextAt_ = 0, startedAt_ = 0;
  bool fail(RealProtocol::GaugeState error, uint32_t now) {
    state = error; millivolts = currentMa = 0;
    configured_ = waiting_ = false; nextAt_ = now + 10000;
    return true;
  }
  bool write(uint8_t reg, uint16_t value) {
    bus_.beginTransmission(address_);
    bus_.write(reg); bus_.write(static_cast<uint8_t>(value >> 8)); bus_.write(static_cast<uint8_t>(value));
    return bus_.endTransmission() == 0;
  }
  bool read(uint8_t reg, uint16_t &value) {
    bus_.beginTransmission(address_); bus_.write(reg);
    if (bus_.endTransmission(false) != 0 || bus_.requestFrom(
        address_, static_cast<uint8_t>(2)) != 2) return false;
    const int hi = bus_.read(), lo = bus_.read();
    if (hi < 0 || lo < 0) return false;
    value = static_cast<uint16_t>((hi << 8) | lo); return true;
  }
};

#ifdef RELAY_POWER_TEST_MODE
#ifndef RELAY_POWER_LOAD_ADDR
#define RELAY_POWER_LOAD_ADDR 0x41
#endif
#ifndef RELAY_POWER_LOAD_SHUNT_OHMS
#define RELAY_POWER_LOAD_SHUNT_OHMS 0.1f
#endif
#ifndef RELAY_POWER_LOAD_OFFSET_MA
#define RELAY_POWER_LOAD_OFFSET_MA 0.0f
#endif
static_assert(RELAY_POWER_LOAD_ADDR >= 0x40 && RELAY_POWER_LOAD_ADDR <= 0x4f &&
    (!RelayPowerTest::MEASURE_LOAD || RELAY_POWER_LOAD_ADDR != REAL_INA219_ADDRESS),
    "Use separate addresses for battery and load INA219 sensors");
static_assert(RELAY_POWER_LOAD_SHUNT_OHMS > 0 && RELAY_POWER_LOAD_SHUNT_OHMS <= 1,
    "Set actual resistance of the load shunt");
#endif

class Monitor {
 public:
  explicit Monitor(TwoWire &wire) : sensor(wire), estimate(REAL_INA219_CAPACITY_MAH,
      REAL_INA219_CHARGE_EFFICIENCY)
#ifdef RELAY_POWER_TEST_MODE
      , loadSensor_(wire, RELAY_POWER_LOAD_ADDR, RELAY_POWER_LOAD_SHUNT_OHMS,
                    RELAY_POWER_LOAD_OFFSET_MA, 1, 0, 6000)
#endif
      {}
  void begin(uint32_t now, const char *role) {
    role_ = role; sensor.begin(now);
#ifdef RELAY_POWER_TEST_MODE
    if (RelayPowerTest::MEASURE_LOAD) loadSensor_.begin(now);
    Serial.printf("RELAY_POWER_TEST,%s,R%u,battery=0x%02X,load=0x%02X\n",
        RelayPowerTest::modeName(), RELAY_ID, REAL_INA219_ADDRESS, RELAY_POWER_LOAD_ADDR);
#endif
    Serial.printf("INA219 %s addr=0x%02X shunt=%.4fohm capacity=%.1fmAh; positive=DISCHARGE\n",
        role_, REAL_INA219_ADDRESS, static_cast<double>(REAL_INA219_SHUNT_OHMS),
        static_cast<double>(REAL_INA219_CAPACITY_MAH));
    Serial.println("Battery percent ESTIMATED. BAT HELP for commands. No SOC restored across power-off.");
#if REAL_BATTERY_NCR18650B_REFERENCE
    Serial.println("BAT_CURVE_REFERENCE: NCR18650B 25C/0.2C graph estimate; Hippo unverified, not hardware cutoff.");
#endif
#if REAL_BATTERY_FLASH_LOG
    flashLog_.begin(now, role, logSample(now));
#endif
  }
  void poll(uint32_t now) {
    const bool changed = sensor.poll(now);
    if (changed) {
      if (sensor.state == RealProtocol::GaugeState::Ok) estimate.sample(now, sensor.millivolts, sensor.currentMa);
      else estimate.invalidate();
#ifdef RELAY_POWER_TEST_MODE
      if (sensor.state == RealProtocol::GaugeState::Ok)
        power.battery.sample(sensor.sampledAt, sensor.millivolts, sensor.currentMa);
      else power.battery.invalidate();
#endif
#ifdef PORTABLE_TEST_LOG
      if (sensor.state == RealProtocol::GaugeState::Ok)
        portable.battery.sample(sensor.sampledAt, sensor.millivolts, sensor.currentMa);
      else portable.battery.invalidate();
#endif
    }
#ifdef RELAY_POWER_TEST_MODE
    if (RelayPowerTest::MEASURE_LOAD) {
      const bool freshLoad = loadSensor_.poll(millis());
      power.loadState = loadSensor_.state;
      if (power.loadState == RealProtocol::GaugeState::Ok &&
          millis() - loadSensor_.sampledAt > 500)
        power.loadState = RealProtocol::GaugeState::Stale;
      if (power.loadState == RealProtocol::GaugeState::Ok) {
        power.loadMv = loadSensor_.millivolts; power.loadMa = loadSensor_.currentMa;
        if (freshLoad) power.load.sample(loadSensor_.sampledAt, power.loadMv, power.loadMa);
      } else {
        power.load.invalidate();
      }
    }
    // Timestamp CSV rows after polling both buses so sample coverage never
    // extends beyond the row timestamp.
    now = millis();
#endif
#ifdef PORTABLE_TEST_LOG
    flushPortable(now, 1);
#endif
    commands(now);
#if REAL_BATTERY_FLASH_LOG
    flashLog_.poll(now, logSample(now));
#endif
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
#ifdef RELAY_POWER_TEST_MODE
  RelayPowerTest::Metrics power;
#endif
#ifdef PORTABLE_TEST_LOG
  PortableTest::Log portable;
  void noteSos(const char *event, uint32_t at, bool active, uint32_t id = 0,
               uint32_t attempt = 0, bool hasPress = false, uint32_t pressAt = 0) {
    portable.push(event, at, active, id, attempt, hasPress, pressAt);
    char press[16] = "";
    if (hasPress) snprintf(press, sizeof(press), "%lu", static_cast<unsigned long>(pressAt));
    Serial.printf("CSV_PORTABLE_EVENT,%s,%u,%lu,%lu,%s,%lu,%lu,%u\n", event, NODE_ID,
        static_cast<unsigned long>(portable.boot), static_cast<unsigned long>(at), press,
        static_cast<unsigned long>(id), static_cast<unsigned long>(attempt), active);
  }
#endif
#if REAL_BATTERY_FLASH_LOG
  bool logActive() const { return flashLog_.active(); }
  uint16_t logId() const { return flashLog_.id(); }
#endif
 private:
#ifdef RELAY_POWER_TEST_MODE
  Ina219 loadSensor_;
#endif
  const char *role_ = "?";
  uint32_t nextLog_ = 0;
  RealProtocol::GaugeState loggedState_ = RealProtocol::GaugeState::Unknown;
  Method loggedMethod_ = Method::Unknown;
  char command_[32]{};
  uint8_t used_ = 0;
  bool tooLong_ = false;
#if REAL_BATTERY_FLASH_LOG
  RealBatteryLog::FlashLogger flashLog_;
  RealBatteryLog::Sample logSample(uint32_t now) const {
    RealBatteryLog::Sample sample;
    sample.state = state(now); sample.method = estimate.method(now);
    sample.sampledAt = sensor.sampledAt; sample.millivolts = sensor.millivolts;
    sample.currentMa = sensor.currentMa; sample.percent = percent(now);
    sample.usedMah = estimate.dischargedMah; sample.chargedMah = estimate.chargedMah;
#ifdef RELAY_POWER_TEST_MODE
    sample.power = &power;
#endif
#ifdef PORTABLE_TEST_LOG
    sample.portable = &portable;
#endif
    return sample;
  }
#endif
#ifdef PORTABLE_TEST_LOG
  void flushPortable(uint32_t now, unsigned budget) {
    while (budget-- && portable.front()) {
      RealBatteryLog::Sample sample = logSample(now);
      sample.portableEvent = portable.front();
      flashLog_.mark(now, sample);
      portable.pop();
    }
  }
#endif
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
#if REAL_BATTERY_FLASH_LOG
            if (flashLog_.active()) Serial.println("BAT_LOG_ERROR,ACTIVE: LOG STOP before BAT RESET; preserve session counters");
            else
#endif
            {
              estimate.reset(); Serial.println("BAT_RESET: next sample returns to VOLTAGE_ESTIMATE");
            }
          } else if (!strcmp(command_, "BAT HELP")) {
            Serial.println("BAT FULL: only after verified full charge + configured capacity; BAT RESET: clear session anchor");
#ifdef PORTABLE_TEST_LOG
          } else if (!strncmp(command_, "TEST SYNC ", 10)) {
            const char *nonce = command_ + 10;
            if (*nonce && strlen(nonce) <= 10 && strspn(nonce, "0123456789") == strlen(nonce)) {
              Serial.printf("CSV_PORTABLE_CLOCK,%s,%u,%lu,%lu\n", nonce, NODE_ID,
                  static_cast<unsigned long>(portable.boot), static_cast<unsigned long>(millis()));
              Serial.printf("CSV_PORTABLE_ROUTE_POLICY,%s,%u,%lu,%u\n", nonce, NODE_ID,
                  static_cast<unsigned long>(portable.boot), RealTestRoute::REQUIRED_RELAY);
            }
          } else if (!strcmp(command_, "LOG STOP")) {
            flushPortable(now, portable.size);
            flashLog_.command(command_, now, logSample(now));
#endif
#if REAL_BATTERY_FLASH_LOG
          } else if (flashLog_.command(command_, now, logSample(now))) {
            // Commands are local; no changes to the 81-byte LoRa protocol.
#endif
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
