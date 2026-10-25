#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "real_logic.h"
#include "real_serial.h"
using namespace RealProtocol;
int assertions = 0;
#define CHECK(condition) do { ++assertions; if (!(condition)) { \
  fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition); exit(1); } } while (0)

Packet gpsPacket(uint32_t seq = 1, uint32_t boot = 1, uint16_t node = 1) {
  Packet p = makePacket(Type::Gps, node, boot);
  p.sequence = seq; p.trackerUptimeMs = seq * 5000; seal(p); return p;
}
Packet sosPacket(uint32_t event = 1, uint32_t attempt = 1, bool active = true) {
  Packet p = gpsPacket(); p.type = Type::Sos; p.eventId = event;
  p.attempt = attempt; p.sos = active; seal(p); return p;
}
void pushFrame(Decoder &d, const Packet &p, bool withRssi = true, uint8_t rawRssi = 166) {
  const auto *bytes = reinterpret_cast<const uint8_t *>(&p);
  for (size_t i = 0; i < sizeof(p); ++i) d.push(bytes[i]);
  if (withRssi) d.push(rawRssi);
}
void testWire() {
  CHECK(checksum(reinterpret_cast<const uint8_t *>("123456789"), 9) == 0x29b1);
  CHECK(sizeof(Packet) < 200);
  auto p = gpsPacket(); CHECK(valid(p));
  p.sequence++; CHECK(!valid(p)); seal(p); CHECK(valid(p));
  p.nodeId = 0; seal(p); CHECK(!valid(p));
  p.nodeId = 254; seal(p); CHECK(valid(p));
  p.nodeId = 255; seal(p); CHECK(!valid(p));
  p = gpsPacket(); p.type = static_cast<Type>(4); seal(p); CHECK(!valid(p));
  p = gpsPacket(); p.routeLength = MAX_HOPS + 1; seal(p); CHECK(!valid(p));
  p = gpsPacket(); p.routeLength = 2; p.route[0] = p.route[1] = 101; seal(p); CHECK(!valid(p));
  p = gpsPacket(); p.batteryPct = 101; seal(p); CHECK(!valid(p));
  p = gpsPacket(); p.gpsFlags = LocationValid; p.latitudeE7 = 900000001; seal(p); CHECK(!valid(p));
  p = sosPacket(); p.eventId = 0; seal(p); CHECK(!valid(p));
  p = sosPacket(); p.attempt = 0; seal(p); CHECK(!valid(p));
}
void testDecoder() {
  Packet p = gpsPacket(123), out; int16_t rssi;
  const auto *bytes = reinterpret_cast<const uint8_t *>(&p);
  for (size_t split = 0; split <= sizeof(p); ++split) {
    Decoder d;
    for (size_t i = 0; i < split; ++i) d.push(bytes[i]);
    CHECK(!d.pop(out, rssi));
    for (size_t i = split; i < sizeof(p); ++i) d.push(bytes[i]);
    d.push(166); CHECK(d.pop(out, rssi)); CHECK(out.sequence == 123); CHECK(rssi == -90);
    CHECK(!d.pop(out, rssi));
  }
  Decoder d;
  for (uint32_t seq = 1; seq <= 4; ++seq) pushFrame(d, gpsPacket(seq));
  for (uint32_t seq = 1; seq <= 4; ++seq) { CHECK(d.pop(out, rssi)); CHECK(out.sequence == seq); }
  CHECK(!d.pop(out, rssi));
  pushFrame(d, gpsPacket(10), false); pushFrame(d, gpsPacket(11));
  CHECK(d.pop(out, rssi)); CHECK(out.sequence == 10); CHECK(rssi == UNKNOWN_RSSI);
  CHECK(d.pop(out, rssi)); CHECK(out.sequence == 11); CHECK(rssi == -90);
  auto corrupt = gpsPacket(); corrupt.latitudeE7 ^= 0x10;
  d.push(0); d.push(255); pushFrame(d, corrupt); pushFrame(d, gpsPacket(20));
  CHECK(d.pop(out, rssi)); CHECK(out.sequence == 20); CHECK(d.badFrames > 0);
  CHECK(d.discardedBytes > 0);
  pushFrame(d, gpsPacket(30), true, 5); CHECK(d.pop(out, rssi)); CHECK(rssi == UNKNOWN_RSSI);
  for (size_t i = 0; i < 20; ++i) d.push(bytes[i]);
  d.expirePartial(); pushFrame(d, gpsPacket(40)); CHECK(d.pop(out, rssi)); CHECK(out.sequence == 40);
  for (int i = 0; i < 600; ++i) d.push(0);
  CHECK(d.overflows > 0); CHECK(d.buffered() <= 512);
}
void testLatestAndBoot() {
  BaseNode n;
  CHECK(acceptAtBase(n, gpsPacket(10), -90, 100).emit);
  CHECK(!acceptAtBase(n, gpsPacket(10), -90, 110).emit);
  CHECK(acceptAtBase(n, gpsPacket(12), -90, 120).gap == 1);
  CHECK(acceptAtBase(n, gpsPacket(11), -90, 130).lateGps);
  CHECK(acceptAtBase(n, gpsPacket(13), -90, 140).emit);
  CHECK(n.cursor.sequence == 13); CHECK(n.cursor.missing == 1);
  auto p = gpsPacket(14); p.trackerUptimeMs = 1; seal(p);
  CHECK(acceptAtBase(n, p, -90, 150).emit); CHECK(n.cursor.boot == 1);
  CHECK(acceptAtBase(n, gpsPacket(1, 2), -90, 160).bootChanged);
  CHECK(n.cursor.sequence == 1); CHECK(n.cursor.missing == 0);
  CHECK(acceptAtBase(n, gpsPacket(100, 1), -90, 170).oldBoot);
  CHECK(n.cursor.boot == 2); CHECK(n.cursor.sequence == 1);
  Cursor c; uint32_t gap;
  CHECK(c.selectBoot(1)); CHECK(c.gps(UINT32_MAX - 1, gap)); CHECK(c.gps(0, gap)); CHECK(gap == 1);
  CHECK(!c.gps(UINT32_MAX, gap)); CHECK(due(5, UINT32_MAX - 5));
}
void testBaseSos() {
  BaseNode n;
  auto result = acceptAtBase(n, gpsPacket(20), -90, 10);
  CHECK(result.emit); CHECK(!result.ack);
  auto s = sosPacket(); s.sequence = 10; seal(s);
  result = acceptAtBase(n, s, -91, 20);
  CHECK(result.ack); CHECK(result.emit); CHECK(n.cursor.sequence == 20);
  CHECK(n.latest.sequence == 20); CHECK(n.cursor.sos == 1);
  result = acceptAtBase(n, s, -91, 30); CHECK(result.ack); CHECK(!result.emit);
  s = sosPacket(2, 1, false); s.sequence = 19; seal(s);
  CHECK(acceptAtBase(n, s, -91, 40).emit); CHECK(n.cursor.sos == 0);
  CHECK(acceptAtBase(n, sosPacket(1), -91, 50).ack); CHECK(n.cursor.sos == 0);
  s = sosPacket(3); s.sequence = 30; seal(s);
  CHECK(acceptAtBase(n, s, -91, 60).emit); CHECK(n.cursor.sequence == 30);
  CHECK(acceptAtBase(n, gpsPacket(29), -91, 70).lateGps); CHECK(n.latest.sequence == 30);
  auto old = sosPacket(5); old.bootId = 1; seal(old);
  CHECK(acceptAtBase(n, gpsPacket(1, 2), -91, 80).emit);
  result = acceptAtBase(n, old, -91, 90); CHECK(result.oldBoot); CHECK(!result.ack);
  BaseNode many[MAX_NODE_ID + 1];
  for (uint16_t id = 1; id <= MAX_NODE_ID; ++id)
    CHECK(acceptAtBase(many[id], gpsPacket(1, 1, id), -90, 10).emit);
}
void testSosTrackerAndButton() {
  SosState s; CHECK(s.change(true, 10)); CHECK(!s.change(true, 20));
  CHECK(s.pending); CHECK(s.event == 1); s.sent(100, 5000);
  auto ack = sosPacket(); ack.type = Type::SosAck;
  ack.nodeId = 2; CHECK(!s.acknowledge(ack, 1, 1)); ack.nodeId = 1;
  ack.bootId = 2; CHECK(!s.acknowledge(ack, 1, 1)); ack.bootId = 1;
  ack.attempt = 2; CHECK(!s.acknowledge(ack, 1, 1)); ack.attempt = 1;
  CHECK(s.acknowledge(ack, 1, 1)); CHECK(!s.pending); CHECK(s.active); CHECK(s.confirmed);
  CHECK(s.change(false, 300)); s.sent(300, 5000);
  CHECK(!s.acknowledge(ack, 1, 1)); ack.eventId = 2; ack.sos = 0;
  CHECK(s.acknowledge(ack, 1, 1)); CHECK(!s.active);
  SosButton b;
  CHECK(b.poll(true, false, 0, 50, 1000, 5000) == 0);
  CHECK(b.poll(false, false, 10, 50, 1000, 5000) == 0);
  CHECK(b.poll(true, false, 20, 50, 1000, 5000) == 0);
  CHECK(b.poll(true, false, 70, 50, 1000, 5000) == 0);
  CHECK(b.poll(true, false, 1069, 50, 1000, 5000) == 0);
  CHECK(b.poll(true, false, 1070, 50, 1000, 5000) == 1);
  CHECK(b.poll(true, true, 10000, 50, 1000, 5000) == 0);  // held cannot cancel same press
  b.poll(false, true, 10001, 50, 1000, 5000); b.poll(false, true, 10051, 50, 1000, 5000);
  b.poll(true, true, 11000, 50, 1000, 5000); b.poll(true, true, 11050, 50, 1000, 5000);
  CHECK(b.poll(true, true, 16049, 50, 1000, 5000) == 0);
  CHECK(b.poll(true, true, 16050, 50, 1000, 5000) == -1);
}
void testRelayAndQueue() {
  RelayState r;
  auto p = gpsPacket(12); CHECK(r.receive(p, 101)); CHECK(!r.receive(gpsPacket(11), 101));
  p.routeLength = 1; p.route[0] = 102; seal(p); CHECK(!r.receive(p, 101));
  CHECK(r.receive(sosPacket(1, 1), 101)); CHECK(!r.receive(sosPacket(1, 1), 101));
  CHECK(r.receive(gpsPacket(100), 101)); CHECK(r.receive(sosPacket(1, 2), 101));
  p = sosPacket(1, 2); p.type = Type::SosAck; p.ackTtl = 4;
  CHECK(r.receive(p, 101)); CHECK(!r.receive(p, 101));
  p.bootId = 2; CHECK(!r.receive(p, 101)); CHECK(r.cursor.boot == 1);
  p = sosPacket(2); CHECK(r.receive(p, 101)); CHECK(!r.receive(sosPacket(1, 3), 101));
  p = gpsPacket(101); p.routeLength = 1; p.route[0] = 101; seal(p); CHECK(!r.receive(p, 101));
  p = gpsPacket(101); p.routeLength = 4; for (int i = 0; i < 4; ++i) p.route[i] = i + 200;
  seal(p); CHECK(!r.receive(p, 101));
  TxQueue q;
  CHECK(q.put(gpsPacket(1), 100)); CHECK(q.put(gpsPacket(2), 150));
  CHECK(!q.peek(100)); CHECK(q.peek(150)->sequence == 2);
  auto s = sosPacket(); CHECK(q.put(s, 150)); CHECK(q.peek(150)->type == Type::Sos);
  p = s; p.type = Type::SosAck; p.ackTtl = 4;
  CHECK(q.put(p, 150)); CHECK(q.peek(150)->type == Type::SosAck); q.sent();
  CHECK(q.peek(150)->type == Type::Sos); q.sent(); CHECK(q.peek(150)->sequence == 2);
  q.discardOldBoot(1, 2); CHECK(!q.peek(150));
  for (uint16_t i = 1; i <= TxQueue::CAPACITY; ++i) CHECK(q.put(gpsPacket(1, 1, i), 100));
  CHECK(!q.put(gpsPacket(1, 1, 33), 100)); CHECK(q.overflows == 1);
  CHECK(q.put(sosPacket(), 100)); CHECK(q.peek(100)->type == Type::Sos);
  CHECK(!q.peek(16000));  // bounded queue TTL, not endlessly stale GPS
}
void testRoundTrip() {
  SosState tracker; CHECK(tracker.change(true, 100)); tracker.sent(100, 5000);
  RelayState r1, r2; BaseNode base;
  Packet s = sosPacket();
  CHECK(r1.receive(s, 101)); s.route[s.routeLength++] = 101; seal(s);
  CHECK(r2.receive(s, 102)); s.route[s.routeLength++] = 102; seal(s);
  auto result = acceptAtBase(base, s, -90, 1000); CHECK(result.emit && result.ack);
  // Drop first ACK. A retry has same event, higher attempt and still traverses both relays.
  tracker.sent(6000, 5000); s = sosPacket(1, 2);
  CHECK(r1.receive(s, 101)); s.route[s.routeLength++] = 101; seal(s);
  CHECK(r2.receive(s, 102)); s.route[s.routeLength++] = 102; seal(s);
  result = acceptAtBase(base, s, -90, 7000); CHECK(!result.emit && result.ack);
  Packet ack = s; ack.type = Type::SosAck; ack.ackTtl = MAX_HOPS; seal(ack);
  CHECK(r2.receive(ack, 102)); --ack.ackTtl; seal(ack);
  CHECK(r1.receive(ack, 101)); --ack.ackTtl; seal(ack);
  CHECK(!r2.receive(ack, 102)); CHECK(tracker.acknowledge(ack, 1, 1));
}
void csvSamples() {
  char line[512];
  auto p = gpsPacket(12); p.batteryPct = 77; p.sos = 1; p.eventId = 1; p.attempt = 1;
  p.gpsFlags = 31; p.gpsAgeMs = 100; p.year = 2026; p.month = 10; p.day = 25;
  p.hour = 1; p.minute = 2; p.second = 3; p.latitudeE7 = -69000000; p.longitudeE7 = 1076000000;
  p.altitudeCm = 123456; p.speedCentiKph = 234; p.satellites = 7; p.hdopCenti = 125;
  seal(p); formatCsvData(line, sizeof(line), p, "Pendaki A", "LANGSUNG", 70000, -90, 1, 1); fputs(line, stdout);
  p = gpsPacket(13); formatCsvData(line, sizeof(line), p, "Pendaki A", "LANGSUNG", 75000, UNKNOWN_RSSI, 0, 1); fputs(line, stdout);
}
int main(int argc, char **argv) {
  if (argc > 1 && strcmp(argv[1], "--csv") == 0) { csvSamples(); return 0; }
  testWire(); testDecoder(); testLatestAndBoot(); testBaseSos();
  testSosTrackerAndButton(); testRelayAndQueue(); testRoundTrip();
  printf("PASS %d assertions; frame=%zu bytes; protocol/base/relay/SOS/decoder/queue\n", assertions, sizeof(Packet));
  return 0;
}
