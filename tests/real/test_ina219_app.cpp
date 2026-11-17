// Actual role entry point, shared app, INA219 driver and protocol together.
#include <stdlib.h>
#if defined(TEST_TRACKER_APP)
#include "../../src/pendaki_real_ina219.cpp"
#else
#include "../../src/relay_real_ina219.cpp"
#endif
#include "real_serial.h"
static int assertions = 0;
#define CHECK(c) do { ++assertions; if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); exit(1); } } while (0)
int main() {
  setup(); CHECK(fakeBootCounter == 1); CHECK(Wire.timeout == 25);
  Wire.busMv = 3800; Wire.shuntRaw = 1000;
#if defined(TEST_TRACKER_APP)
  CHECK(Wire.sda == 22 && Wire.scl == 23);
  updateBattery(0); CHECK(batteryPct == UNKNOWN_BATTERY);
  updateBattery(70); CHECK(batteryPct <= 100);
  gps.location.valid = true; gps.location.ageMs = 10;
  Packet p = snapshot(Type::Gps, 3); CHECK(p.batteryPct == batteryPct);
  CHECK(p.gpsFlags & LocationValid); CHECK(valid(p));
  char text[512]; CHECK(formatCsvData(text, sizeof(text), p, "H01", "LANGSUNG", 4, -90, 0, 0) > 0);
  CHECK(strstr(text, "CSV_DATA")); CHECK(strstr(text, ",-6.9000000,107.6000000,"));
#if REAL_BATTERY_NCR18650B_REFERENCE
  // Exercise the real sensor conversion, portable snapshot and base CSV together.
  Wire.busMv = 2968; Wire.shuntRaw = 200;
  updateBattery(200); updateBattery(270);
  CHECK(batteryPct == 3);
  p = snapshot(Type::Gps, 270); CHECK(p.batteryPct == 3); CHECK(valid(p));
  CHECK(formatCsvData(text, sizeof(text), p, "H01", "LANGSUNG", 271, -90, 0, 0) > 0);
  CHECK(strstr(text, ",3,0\n"));
#endif
  const uint32_t oldSequence = sequence;
  Wire.present = false; updateBattery(1000); CHECK(batteryPct == UNKNOWN_BATTERY);
  p = snapshot(Type::Gps, 1000); CHECK(valid(p)); CHECK(p.batteryPct == UNKNOWN_BATTERY);
  CHECK(sequence == oldSequence);
  // Sensor errors don't disable radio or the independently acknowledged SOS.
  changeSos(true, 1000); p = snapshot(Type::Sos, 1000); p.attempt = 1; seal(p);
  CHECK(valid(p)); CHECK(p.sos == 1); CHECK(p.batteryPct == UNKNOWN_BATTERY);
  radio.ready = true; fakeMillis = 2000; loop(); CHECK(radio.txCount == 1);
  memcpy(&p, radio.uart.tx, sizeof(p)); CHECK(p.type == Type::Sos); CHECK(valid(p));
  Wire.present = true; updateBattery(11000); updateBattery(11070);
  CHECK(batteryPct <= 100); CHECK(batteryMonitor.estimate.method(11070) == RealBattery::Method::Voltage);
  printf("PASS %d assertions; actual portable INA219 + GPS snapshot + SOS despite sensor loss\n", assertions);
#else
  CHECK(Wire.sda == 21 && Wire.scl == 22);
  batteryMonitor.poll(0); batteryMonitor.poll(70); reportOwnBattery(2000);
  const Packet *next = outgoing.peek(2000); CHECK(next != nullptr);
  CHECK(next->type == Type::RelayStatus); CHECK(next->nodeId == RELAY_ID);
  CHECK(next->sequence == 1 && next->bootId == 1); CHECK(valid(*next));
  CHECK(relayBatteryData(*next).millivolts == 3810);
  char text[256]; CHECK(formatRelayBattery(text, sizeof(text), *next, "LANGSUNG", 2100, -90) > 0);
  CHECK(strstr(text, "CSV_RELAY_BATTERY,101,1,1,")); CHECK(!strstr(text, "CSV_DATA"));
#if REAL_BATTERY_NCR18650B_REFERENCE
  CHECK(next->batteryPct == 73);
  CHECK(strstr(text, ",73,3.810,OK,"));
#endif
  Packet sos = makePacket(Type::Sos, 1, 1); sos.eventId = 1; sos.attempt = 1; sos.sos = 1; seal(sos);
  handle(sos, -91, 2000); CHECK(outgoing.peek(3000)->type == Type::Sos);
  outgoing.sent(); CHECK(outgoing.peek(3000)->type == Type::RelayStatus);
  const uint32_t before = dropped; handle(*next, -90, 2100); CHECK(dropped == before + 1);
  outgoing.sent();
  // A fresh low-voltage sample must reach the relay packet and both base formats.
  Wire.busMv = 2968; Wire.shuntRaw = 200;
  batteryMonitor.poll(31900); batteryMonitor.poll(31970);
  reportOwnBattery(32000); next = outgoing.peek(32000); CHECK(next != nullptr); CHECK(valid(*next));
  CHECK(next->sequence == 2); CHECK(relayBatteryData(*next).millivolts == 2970);
#if REAL_BATTERY_NCR18650B_REFERENCE
  CHECK(next->batteryPct == 3);
  formatRelayBattery(text, sizeof(text), *next, "LANGSUNG", 32010, -90);
  CHECK(strstr(text, ",3,2.970,OK,"));
  CHECK(formatRelayBatteryHuman(text, sizeof(text), *next, "LANGSUNG", -90) > 0);
  CHECK(strstr(text, "RELAY R101 | Baterai 3% | Tegangan 2.970 V"));
#else
  CHECK(next->batteryPct == 0);
#endif
  outgoing.sent(); Wire.present = false; batteryMonitor.poll(33000);
  reportOwnBattery(62000); next = outgoing.peek(62000); CHECK(next != nullptr); CHECK(valid(*next));
  CHECK(next->batteryPct == UNKNOWN_BATTERY); CHECK(relayBatteryData(*next).millivolts == 0);
  CHECK(relayBatteryData(*next).state == GaugeState::IoError);
  formatRelayBattery(text, sizeof(text), *next, "LANGSUNG", 62010, -90);
  CHECK(strstr(text, ",-,-,IO_ERROR,-,"));
  printf("PASS %d assertions; actual INA219 relay status + base format + SOS priority\n", assertions);
#endif
}
