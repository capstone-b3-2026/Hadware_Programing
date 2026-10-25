#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "real_logic.h"
#include "real_serial.h"
using namespace RealProtocol;
static int assertions = 0;
#define CHECK(c) do { ++assertions; if (!(c)) { \
  fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); exit(1); } } while (0)
Packet status(uint16_t relay = 1001, uint32_t sequence = 1, uint32_t boot = 1) {
  auto p = makePacket(Type::RelayStatus, relay, boot);
  p.sequence = sequence; p.trackerUptimeMs = 1000; p.batteryPct = 77;
  RelayBatteryData data{};
  data.state = GaugeState::Ok; data.millivolts = 3850; data.sampleAgeMs = 100;
  setRelayBatteryData(p, data); seal(p); return p;
}
void testProtocol() {
  auto p = status(); CHECK(valid(p)); CHECK(sizeof(p) == 81);
  Decoder decoder; const auto *bytes = reinterpret_cast<const uint8_t *>(&p);
  for (size_t i = 0; i < sizeof(p); ++i) decoder.push(bytes[i]); decoder.push(166);
  Packet out; int16_t rssi; CHECK(decoder.pop(out, rssi)); CHECK(rssi == -90);
  CHECK(out.nodeId == 1001); CHECK(relayBatteryData(out).millivolts == 3850);
  BaseNode tracker; auto result = acceptAtBase(tracker, p, -90, 2000);
  CHECK(!result.emit && !result.ack); CHECK(tracker.cursor.boot == 0);
  RelayState relay; CHECK(!relay.receive(p, 102)); CHECK(relay.cursor.boot == 0);
  char line[256]; CHECK(formatCsvData(line, sizeof(line), p, "bad", "LANGSUNG", 1000, -90, 0, 0) == -1);
  CHECK(formatRelayBattery(line, sizeof(line), p, "LANGSUNG", 1100, -90) > 0);
  CHECK(strstr(line, ",77,3.850,OK,100,LANGSUNG,0,-90"));
  CHECK(formatRelayBatteryHuman(line, sizeof(line), p, "LANGSUNG", -90) > 0);
  CHECK(strstr(line, "RELAY R1001 | Baterai 77% | Tegangan 3.850 V"));
  auto data = relayBatteryData(p); data.state = GaugeState::NoDevice;
  setRelayBatteryData(p, data); seal(p); CHECK(!valid(p));
  p.batteryPct = UNKNOWN_BATTERY; data.millivolts = 0; data.sampleAgeMs = UINT32_MAX;
  setRelayBatteryData(p, data); seal(p); CHECK(valid(p));
  formatRelayBattery(line, sizeof(line), p, "LANGSUNG", 1100, UNKNOWN_RSSI);
  CHECK(strstr(line, ",-,-,NO_DEVICE,-,LANGSUNG,0,-"));
  p = status(); p.nodeId = 65535; seal(p); CHECK(!valid(p));
  p = status(); data = relayBatteryData(p); data.reserved = 1; setRelayBatteryData(p, data); seal(p); CHECK(!valid(p));
  p = status(); p.sos = 1; seal(p); CHECK(!valid(p));
  p = status(); p.gpsFlags = LocationValid; seal(p); CHECK(!valid(p));
  p = status(); ageRelayStatus(p, 14900); CHECK(valid(p)); CHECK(relayBatteryData(p).state == GaugeState::Ok);
  ageRelayStatus(p, 1); CHECK(valid(p)); CHECK(relayBatteryData(p).state == GaugeState::Stale);
  CHECK(p.batteryPct == UNKNOWN_BATTERY);
}
void testCacheAndPriority() {
  RelayStatusCache cache;
  CHECK(cache.accept(status(101, 10, 2))); CHECK(!cache.accept(status(101, 10, 2)));
  CHECK(!cache.accept(status(101, 9, 2))); CHECK(!cache.accept(status(101, 100, 1)));
  CHECK(cache.accept(status(101, 1, 3)));
  for (uint16_t id = 1000; id < 1031; ++id) CHECK(cache.accept(status(id)));
  CHECK(!cache.accept(status(2000))); CHECK(cache.full == 1);
  TxQueue q; CHECK(q.put(status(101, 1), 2000, 1000)); CHECK(q.put(status(101, 2), 2000, 1100));
  CHECK(q.peek(2000)->sequence == 2); CHECK(q.selectedAgeMs(2000) == 900);
  auto gps = makePacket(Type::Gps, 101, 20); gps.sequence = 3; seal(gps);
  CHECK(q.put(gps, 2000)); CHECK(q.peek(2000)->type == Type::Gps);
  q.discardOldBoot(101, 30); CHECK(q.peek(2000)->type == Type::RelayStatus);
  q.discardOldBoot(101, 2, true); CHECK(q.empty());
  for (uint16_t id = 1; id <= TxQueue::CAPACITY; ++id) CHECK(q.put(status(id), 2000));
  CHECK(!q.put(status(100), 2000)); CHECK(q.put(gps, 2000)); CHECK(q.peek(2000)->type == Type::Gps);
  auto sos = makePacket(Type::Sos, 1, 1); sos.eventId = 1; sos.attempt = 1; sos.sos = 1; seal(sos);
  CHECK(q.put(sos, 2000)); CHECK(q.peek(2000)->type == Type::Sos);
  sos.type = Type::SosAck; sos.ackTtl = 4; seal(sos);
  CHECK(q.put(sos, 2000)); CHECK(q.peek(2000)->type == Type::SosAck);
}
void testLegacyGolden() {
  const uint8_t golden[] = {
    0x4c,0x52,0x41,0x32,0x02,0x01,0x51,0x00,0x01,0x00,0x07,0x00,0x00,0x00,0x2a,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xff,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x80,0x00,0x80,0x00,0x80,0x00,0x80,0x10,0x27,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xff,0xff,
    0xff,0xff,0x00,0x00,0xff,0xff,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x42,0x9a
  };
  auto gps = makePacket(Type::Gps, 1, 7); gps.sequence = 42; gps.trackerUptimeMs = 10000; seal(gps);
  CHECK(sizeof(golden) == sizeof(gps)); CHECK(memcmp(golden, &gps, sizeof(gps)) == 0);
}
int main() {
  testProtocol(); testCacheAndPriority(); testLegacyGolden();
  printf("PASS %d assertions; generic relay status/priority/legacy wire (no battery driver)\n", assertions);
}
