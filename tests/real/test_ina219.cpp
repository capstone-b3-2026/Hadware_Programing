#include <stdio.h>
#include <stdlib.h>
#include <Arduino.h>
#include "config.h"
#include "real_config.h"
#include "ina219_battery.h"
using namespace RealBattery;
using namespace RealProtocol;
static int assertions = 0;
#define CHECK(c) do { ++assertions; if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); exit(1); } } while (0)
#define NEAR(a,b,t) CHECK(fabsf((a)-(b)) < (t))

void mathTests() {
  // Reference graph estimates must preserve low/empty/unknown states.
  Estimate nearEmpty(3350);
  CHECK(nearEmpty.sample(0, 2970, 4.3f));
#if REAL_BATTERY_NCR18650B_REFERENCE
  CHECK(nearEmpty.percent(0) == 3);
  CHECK(nearEmpty.sample(1, 3300, 4.3f)); CHECK(nearEmpty.percent(1) == 14);
  CHECK(nearEmpty.sample(1, 2900, 4.3f)); CHECK(nearEmpty.percent(1) == 3);
  CHECK(nearEmpty.sample(1, 2850, 4.3f)); CHECK(nearEmpty.percent(1) == 2);
#else
  CHECK(nearEmpty.percent(0) == 0);
  CHECK(nearEmpty.sample(1, 3300, 4.3f)); CHECK(nearEmpty.percent(1) == 0);
#endif
  CHECK(nearEmpty.sample(2, 2500, 4.3f)); CHECK(nearEmpty.percent(2) == 0);
  CHECK(nearEmpty.sample(3, 4200, 4.3f)); CHECK(nearEmpty.percent(3) == 100);
  CHECK(!nearEmpty.sample(4, 5000, 4.3f)); CHECK(nearEmpty.percent(4) == 255);
  uint8_t previous = 0;
  for (int mv = 2500; mv <= 4500; mv += 5) {
    const uint8_t pct = voltagePercent(static_cast<float>(mv));
    CHECK(pct >= previous); CHECK(pct <= 100); previous = pct;
  }
  Estimate e(2000);
  CHECK(e.percent(0) == 255); CHECK(!e.markFull(0));
  CHECK(e.sample(0, 4200, 100)); CHECK(e.markFull(0));
  // 100mA for 2h -> 200mAh -> 90%, no giant time jump is assumed observed.
  for (uint32_t t = 1000; t <= 7200000; t += 1000) e.sample(t, 3800, 100);
  CHECK(e.method(7200000) == Method::Coulomb); CHECK(e.percent(7200000) == 90);
  NEAR(e.dischargedMah, 200, 0.05f);
  for (uint32_t t = 7201000; t <= 10800000; t += 1000) e.sample(t, 4000, -100);
  CHECK(e.percent(10800000) == 95); NEAR(e.chargedMah, 100, 0.06f);
  // Missing time invalidates the reference rather than silently integrating it.
  e.sample(10810000, 3800, 100); CHECK(e.method(10810000) == Method::Voltage);
#if REAL_BATTERY_NCR18650B_REFERENCE
  CHECK(e.percent(10810000) == 72);
#else
  CHECK(e.percent(10810000) == 60);
#endif
  CHECK(e.percent(10816000) == 255);
  e.invalidate(); CHECK(e.percent(10810000) == 255);
  CHECK(!e.sample(10820000, NAN, 100)); CHECK(!e.sample(10821000, 3800, INFINITY));
  CHECK(!e.sample(10822000, 5000, 100));
  Estimate unknown;
  unknown.sample(0, 4200, 0); CHECK(!unknown.markFull(0)); CHECK(unknown.method(0) == Method::Voltage);
  Estimate low(1000); low.sample(0, 3900, 0); CHECK(!low.markFull(0));
  // Unsigned millisecond rollover and trapezoidal integration across sign.
  Estimate wrap(1000); wrap.sample(UINT32_MAX - 499, 4200, 3600); CHECK(wrap.markFull(UINT32_MAX - 499));
  wrap.sample(500, 4000, 3600); NEAR(wrap.dischargedMah, 1, 0.001f);
  Estimate cross(1000); cross.sample(0, 4200, 3600); cross.sample(1000, 4000, -3600);
  NEAR(cross.dischargedMah, 0.25f, 0.001f); NEAR(cross.chargedMah, 0.25f, 0.001f);
  Estimate eta(1000, 0.9f); eta.sample(0, 4200, 3600); CHECK(eta.markFull(0));
  for (uint32_t t = 1000; t <= 360000; t += 1000) eta.sample(t, 3800, 3600);
  CHECK(eta.percent(360000) == 64);
  for (uint32_t t = 361000; t <= 720000; t += 1000) eta.sample(t, 4000, -3600);
  CHECK(eta.percent(720000) == 96); eta.reset(); CHECK(eta.percent(720000) == 255);
}
void driverTests() {
  TwoWire w; Ina219 sensor(w); sensor.begin(0);
  CHECK(!sensor.poll(0)); CHECK(w.config == 0x19fb); CHECK(!sensor.poll(1));
  CHECK(sensor.poll(70)); CHECK(sensor.state == GaugeState::Ok);
  NEAR(sensor.millivolts, 3810, 0.001f); NEAR(sensor.currentMa, 100, 0.001f);
  w.shuntRaw = -1000; CHECK(!sensor.poll(1000)); CHECK(sensor.poll(1070));
  NEAR(sensor.millivolts, 3790, 0.001f); NEAR(sensor.currentMa, -100, 0.001f);
  w.present = false; CHECK(sensor.poll(2000)); CHECK(sensor.state == GaugeState::IoError);
  CHECK(sensor.millivolts == 0); CHECK(!sensor.poll(3000));
  CHECK(sensor.poll(12000)); CHECK(sensor.state == GaugeState::NoDevice);
  w.present = true; CHECK(!sensor.poll(22000)); CHECK(sensor.poll(22070)); CHECK(sensor.state == GaugeState::Ok);
  w.ready = false; CHECK(!sensor.poll(23000)); CHECK(!sensor.poll(23070));
  CHECK(sensor.poll(23150)); CHECK(sensor.state == GaugeState::Stale);
  w.ready = true; w.shortRead = true; CHECK(!sensor.poll(33150)); CHECK(sensor.poll(33220)); CHECK(sensor.state == GaugeState::IoError);
  w.shortRead = false; w.wrongConfig = true;
  CHECK(!sensor.poll(43220)); CHECK(sensor.poll(43290)); CHECK(sensor.state == GaugeState::Invalid);
  w.wrongConfig = false; w.overflow = true;
  CHECK(!sensor.poll(53290)); CHECK(sensor.poll(53360)); CHECK(sensor.state == GaugeState::Invalid);
  w.overflow = false; w.shuntRaw = 32000;
  CHECK(!sensor.poll(63360)); CHECK(sensor.poll(63430)); CHECK(sensor.state == GaugeState::Invalid);
  w.shuntRaw = 0; w.busMv = 5000;
  CHECK(!sensor.poll(73430)); CHECK(sensor.poll(73500)); CHECK(sensor.state == GaugeState::Invalid);
}
void monitorTests() {
  Serial.clear(); TwoWire w; Monitor m(w); m.begin(0, "TEST");
  CHECK(strstr(Serial.output, "No SOC restored"));
  m.poll(0); CHECK(m.percent(0) == 255); m.poll(70);
  CHECK(m.percent(70) <= 100); CHECK(m.payload(70).millivolts == 3810);
  CHECK(m.state(6000) == GaugeState::Stale); CHECK(m.percent(6000) == 255);
  // Both commands are bounded and a full anchor needs measured capacity + high V.
  Serial.clear(); Serial.feed("BAT FULL\n"); m.poll(71);
  CHECK(strstr(Serial.output, "BAT_FULL_REJECTED"));
  w.busMv = 4200; w.shuntRaw = 0; m.poll(1000); m.poll(1070);
  Serial.clear(); Serial.feed("BAT FULL\n"); m.poll(1071);
  CHECK(strstr(Serial.output, "BAT_FULL_ACCEPTED")); CHECK(m.estimate.method(1071) == Method::Coulomb);
  Serial.clear(); Serial.feed("BAT RESET\n"); m.poll(1072);
  CHECK(strstr(Serial.output, "BAT_RESET")); CHECK(m.percent(1072) == 255);
  Serial.clear(); Serial.feed("xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxBAT FULL\n");
  for (int i = 0; i < 5; ++i) m.poll(1073 + i);
  CHECK(strstr(Serial.output, "BAT_COMMAND_TOO_LONG")); CHECK(!strstr(Serial.output, "BAT_FULL_ACCEPTED"));
  w.present = false; m.poll(2000); CHECK(m.percent(2000) == 255);
  auto data = m.payload(2000); CHECK(data.millivolts == 0); CHECK(data.sampleAgeMs == UINT32_MAX);
  Packet p = makePacket(Type::RelayStatus, 1001, 1); p.sequence = 1;
  setRelayBatteryData(p, data); p.batteryPct = m.percent(2000); seal(p); CHECK(valid(p));
}
int main() {
  mathTests(); driverTests(); monitorTests();
  printf("PASS %d assertions; INA219 conversion/faults, charge integration, commands, recovery\n", assertions);
}
