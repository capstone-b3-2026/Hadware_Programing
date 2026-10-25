// Compile the ACTUAL firmware dispatcher against fake peripherals, not a copy.
#include <stdlib.h>
#if defined(TEST_RELAY_APP)
#include "../../src/relay_real.cpp"
#else
#include "../../src/base_real.cpp"
#endif
static int assertions = 0;
#define CHECK(c) do { ++assertions; if (!(c)) { \
  fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); exit(1); } } while (0)
Packet battery(uint16_t id, uint32_t seq = 1) {
  Packet p = makePacket(Type::RelayStatus, id, 1);
  p.sequence = seq; p.trackerUptimeMs = 1000; p.batteryPct = 77;
  RelayBatteryData data{};
  data.millivolts = 3850; data.state = GaugeState::Ok; data.sampleAgeMs = 100;
  setRelayBatteryData(p, data); seal(p); return p;
}
void queueRx(const Packet &p) {
  const uint8_t *raw = reinterpret_cast<const uint8_t *>(&p);
  for (size_t i = 0; i < sizeof(p); ++i) radio.uart.rx[radio.uart.rxEnd++] = raw[i];
  radio.uart.rx[radio.uart.rxEnd++] = 166;
}
int main() {
  setup(); Serial.clear();
#if defined(TEST_RELAY_APP)
  CHECK(fakeBootCounter == 0);  // no sensor variant does not initialize gauge/NVS
  Packet p = battery(1001);
  handle(p, -90, 1000); CHECK(!outgoing.empty());
  const Packet *next = outgoing.peek(2000); CHECK(next != nullptr);
  CHECK(next->type == Type::RelayStatus); CHECK(next->nodeId == 1001);
  CHECK(next->routeLength == 1); CHECK(next->route[0] == RELAY_ID);
  CHECK(next->hopRssi[0] == -90); CHECK(valid(*next));
  handle(p, -90, 1100); CHECK(relayBatteryCache.dropped == 1);
  CHECK(outgoing.peek(2000)->sequence == 1);
  // Higher priority SOS remains independent of relay battery state.
  Packet sos = makePacket(Type::Sos, 1, 1);
  sos.eventId = 1; sos.attempt = 1; sos.sos = 1; seal(sos);
  handle(sos, -91, 1000); CHECK(outgoing.peek(2000)->type == Type::Sos);
  outgoing.sent(); CHECK(outgoing.peek(2000)->type == Type::RelayStatus);
  const uint32_t before = dropped; handle(battery(RELAY_ID), -90, 1100);
  CHECK(dropped == before + 1);  // own status is not echoed
  radio.ready = true; fakeMillis = 2500; loop();
  Packet transmitted; memcpy(&transmitted, radio.uart.tx, sizeof(transmitted));
  CHECK(valid(transmitted)); CHECK(transmitted.type == Type::RelayStatus);
  CHECK(relayBatteryData(transmitted).sampleAgeMs == 1600);
  CHECK(radio.txCount == 1); CHECK(outgoing.empty());
  printf("PASS %d assertions; actual sensor-free relay forwards status + preserves SOS priority\n", assertions);
#else
  Packet p = battery(1001);
  handle(p, -90, 2000);
  CHECK(strstr(Serial.output, "CSV_RELAY_BATTERY,1001,1,1,1000,2000,77,3.850,OK,100,LANGSUNG,0,-90"));
  CHECK(strstr(Serial.output, "RELAY R1001 | Baterai 77% | Tegangan 3.850 V | OK"));
  CHECK(!strstr(Serial.output, "CSV_DATA")); CHECK(!strstr(Serial.output, "CSV_BOOT"));
  CHECK(outgoing.empty()); CHECK(radio.txCount == 0);
  Serial.clear(); handle(p, -90, 2100); CHECK(Serial.used == 0);
  p.sequence = 0; seal(p); handle(p, -90, 2200); CHECK(Serial.used == 0);
  // Relay and hiker can have the same numeric ID without touching each other.
  Packet gps = makePacket(Type::Gps, 101, 7); gps.sequence = 5; seal(gps);
  handle(gps, -80, 3000); CHECK(nodes[101].cursor.sequence == 5);
  Serial.clear(); handle(battery(101), -90, 3100);
  CHECK(nodes[101].cursor.boot == 7); CHECK(nodes[101].cursor.sequence == 5);
  CHECK(!strstr(Serial.output, "CSV_DATA"));
  p = makePacket(Type::RelayStatus, 101, 1);
  p.sequence = 2; p.trackerUptimeMs = 3200;
  RelayBatteryData missing{}; missing.state = GaugeState::NoDevice; missing.sampleAgeMs = UINT32_MAX;
  setRelayBatteryData(p, missing); seal(p);
  Serial.clear(); handle(p, -90, 3300);
  CHECK(strstr(Serial.output, ",-,-,NO_DEVICE,-,"));
  CHECK(strstr(Serial.output, "Baterai - | Tegangan - | NO_DEVICE"));
  CHECK(outgoing.empty());
  // Mixed live UART traffic takes the correct dispatcher branch on real loop().
  queueRx(battery(1001, 2)); gps.sequence = 6; seal(gps); queueRx(gps);
  Serial.clear(); radio.ready = true; fakeMillis = 4000; loop();
  CHECK(strstr(Serial.output, "CSV_RELAY_BATTERY,1001,1,2,"));
  CHECK(strstr(Serial.output, "CSV_DATA,6,101,"));
  CHECK(nodes[101].cursor.boot == 7); CHECK(nodes[101].cursor.sequence == 6);
  CHECK(outgoing.empty()); CHECK(radio.txCount == 0);
  printf("PASS %d assertions; actual base UART + terminal output + relay/hiker isolation\n", assertions);
#endif
}
