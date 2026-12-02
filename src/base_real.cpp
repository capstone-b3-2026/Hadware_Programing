// Base confirms SOS receipt automatically. Routine GPS never receives an ACK.
#include <esp_system.h>
#include "real_radio.h"
#include "real_serial.h"
#include "real_test_route.h"
using namespace RealProtocol;
using namespace RealFirmware;
namespace {
Radio radio;
TxQueue outgoing;
BaseNode nodes[MAX_NODE_ID + 1]{};
RelayStatusCache relayBatteryCache;
uint32_t nextInit = 0, nextStats = 0, lateGps = 0, retiredBoot = 0, sosDuplicates = 0;
uint32_t rejectedRoute = 0;

void emit(const BaseNode &n, uint32_t now, uint32_t gap) {
  Packet p = n.latest;
  p.sos = n.cursor.sos;
  // A delayed SOS uses latest cached position; never roll the GPS cursor back.
  if (now - n.receivedAt > GPS_MAX_FIX_AGE_MS ||
      ((p.gpsFlags & LocationValid) &&
       static_cast<uint64_t>(p.gpsAgeMs) + now - n.receivedAt > GPS_MAX_FIX_AGE_MS)) {
    p.gpsFlags = 0; p.hdopCenti = UINT16_MAX; p.satellites = 0;
  }
  char node[24], route[48], line[512];
  nodeLabel(p.nodeId, node, sizeof(node)); routeLabel(p, route, sizeof(route));
  int length = formatCsvData(line, sizeof(line), p, node, route, now, n.rssi, gap, n.cursor.missing);
  if (length > 0 && static_cast<size_t>(length) < sizeof(line)) Serial.print(line);
  Serial.printf("CSV_LINK,%u,%lu,%lu", p.nodeId, static_cast<unsigned long>(p.bootId),
                static_cast<unsigned long>(p.sequence));
  for (uint8_t i = 0; i < p.routeLength; ++i) {
    Serial.printf(",R%u:", p.route[i]);
    if (p.hopRssi[i] == UNKNOWN_RSSI) Serial.print('-'); else Serial.print(p.hopRssi[i]);
  }
  Serial.println();
}
void handle(const Packet &p, int16_t rssi, uint32_t now) {
  // Reject BEFORE latest-wins, SOS state, PDR counters, CSV output or ACK.
  // A direct copy must not consume the sequence/event before the relay copy.
  if (!RealTestRoute::acceptsAtBase(p)) {
    ++rejectedRoute;
    Serial.printf("CSV_ROUTE_REJECT,BASE,%u,%lu,%lu,%u\n", p.nodeId,
        static_cast<unsigned long>(p.bootId), static_cast<unsigned long>(p.sequence),
        RealTestRoute::REQUIRED_RELAY);
    return;
  }
  if (p.type == Type::RelayStatus) {
    if (!relayBatteryCache.accept(p)) return;
    Packet status = p; ageRelayStatus(status, 0);
    char route[48], line[256]; routeLabel(status, route, sizeof(route));
    const int length = formatRelayBattery(line, sizeof(line), status, route, now, rssi);
    if (length > 0 && static_cast<size_t>(length) < sizeof(line)) Serial.print(line);
    const int human = formatRelayBatteryHuman(line, sizeof(line), status, route, rssi);
    if (human > 0 && static_cast<size_t>(human) < sizeof(line)) Serial.print(line);
    return;  // No tracker indexing, CSV_DATA, SOS ACK, or tracker PDR updates.
  }
  if (p.type == Type::SosAck) return;
  BaseNode &n = nodes[p.nodeId];
  const BaseResult result = acceptAtBase(n, p, rssi, now);
  if (result.oldBoot) { ++retiredBoot; return; }
  if (result.bootChanged) {
    outgoing.discardOldBoot(p.nodeId, p.bootId);
    Serial.printf("CSV_BOOT,%u,%lu\n", p.nodeId, static_cast<unsigned long>(p.bootId));
  }
  if (result.lateGps) ++lateGps;
  if (result.ack) {
    // Re-ACK retry SOS: a lost ACK must not strand the tracker.
    Packet ack = p; ack.type = Type::SosAck; ack.ackTtl = MAX_HOPS;
    seal(ack); outgoing.put(ack, now + jitter(30, 150));
    if (!result.emit) ++sosDuplicates;
    else Serial.printf("CSV_SOS,%u,%lu,%lu,%u,BASE_RECEIVED\n", p.nodeId,
             static_cast<unsigned long>(p.bootId), static_cast<unsigned long>(p.eventId), p.sos);
  }
  if (result.emit) emit(n, now, result.gap);
}
}  // namespace
void setup() {
  Serial.begin(115200); randomSeed(esp_random());
  Serial.println("REAL_V2 BASE: GPS latest-only, automatic SOS receipt ACK, no CFG, no GPS RTT");
  if (RealTestRoute::REQUIRED_RELAY)
    Serial.printf("TEST_ROUTE_REQUIRED,R%u; direct GPS/SOS rejected before acceptance\n",
                  RealTestRoute::REQUIRED_RELAY);
}
void loop() {
  const uint32_t now = millis();
  if (!radio.ready && due(now, nextInit)) {
    radio.begin(); nextInit = millis() + 10000;
    if (!radio.ready) Serial.println("RADIO_INIT_FAILED; retry in 10s");
  }
  radio.poll(now);
  Packet p; int16_t rssi;
  for (int budget = 8; budget-- && radio.decoder.pop(p, rssi);) handle(p, rssi, now);
  const Packet *next = outgoing.peek(now);
  if (next && radio.send(*next, now)) outgoing.sent();
  if (due(now, nextStats)) {
    nextStats = now + 30000; radioStats(radio, outgoing.overflows);
    Serial.printf("CSV_BASE_STATS,%lu,%lu,%lu\n", static_cast<unsigned long>(lateGps),
                  static_cast<unsigned long>(retiredBoot), static_cast<unsigned long>(sosDuplicates));
    if (RealTestRoute::REQUIRED_RELAY)
      Serial.printf("CSV_ROUTE_REJECT_STATS,BASE,%lu\n", static_cast<unsigned long>(rejectedRoute));
    Serial.printf("CSV_RELAY_BATTERY_STATS,BASE,%lu,%lu\n",
        static_cast<unsigned long>(relayBatteryCache.dropped), static_cast<unsigned long>(relayBatteryCache.full));
  }
  delay(1);
}
