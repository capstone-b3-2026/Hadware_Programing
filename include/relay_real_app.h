#pragma once
// Relay forwarding engine; battery receiver is sensor-independent.
#include <esp_system.h>
#include "real_radio.h"
#if defined(REAL_USE_INA219)
#include "ina219_battery.h"
#endif
using namespace RealProtocol;
using namespace RealFirmware;
namespace {
Radio radio;
TxQueue outgoing;
RelayState nodes[MAX_NODE_ID + 1]{};
RelayStatusCache relayBatteryCache;
uint32_t nextInit = 0, nextStats = 0, dropped = 0;
#if defined(REAL_USE_INA219)
RealBattery::Monitor batteryMonitor(Wire);
uint32_t batteryBoot = 0, batterySequence = 0, nextBatteryReport = 0;
void reportOwnBattery(uint32_t now) {
  if (!batteryBoot || !due(now, nextBatteryReport)) return;
  nextBatteryReport = now + 30000;
  Packet p = makePacket(Type::RelayStatus, RELAY_ID, batteryBoot);
  p.sequence = ++batterySequence; p.trackerUptimeMs = now;
  p.batteryPct = batteryMonitor.percent(now);
  setRelayBatteryData(p, batteryMonitor.payload(now)); seal(p);
  outgoing.put(p, now, now);  // existing queue keeps SOS ACK > SOS > GPS > battery
}
#endif

void handleRelayBattery(Packet p, int16_t rssi, uint32_t now) {
  if (p.nodeId == RELAY_ID || p.routeLength >= MAX_HOPS || containsRelay(p, RELAY_ID)) {
    ++dropped; return;
  }
  RelayStatusCache candidate = relayBatteryCache;
  if (!candidate.accept(p)) { relayBatteryCache = candidate; return; }
  p.route[p.routeLength] = RELAY_ID;
  p.hopRssi[p.routeLength++] = rssi; seal(p);
  if (outgoing.put(p, now + jitter(800, 1400), now)) {
    outgoing.discardOldBoot(p.nodeId, p.bootId, true);
    relayBatteryCache = candidate;
  }
}
void handle(Packet p, int16_t rssi, uint32_t now) {
  // Dispatch status BEFORE indexing the tracker table: RELAY_ID can exceed 254.
  if (p.type == Type::RelayStatus) { handleRelayBattery(p, rssi, now); return; }
  auto &state = nodes[p.nodeId];
  RelayState candidate = state;
  if (!candidate.receive(p, RELAY_ID)) { ++dropped; return; }
  if (state.cursor.boot != candidate.cursor.boot)
    outgoing.discardOldBoot(p.nodeId, p.bootId);
  uint32_t at;
  if (p.type == Type::SosAck) {
    --p.ackTtl;
    at = now + jitter(RELAY_ACK_FORWARD_DELAY_MS,
                      RELAY_ACK_FORWARD_DELAY_MS + RELAY_ACK_JITTER_MS);
  } else {
    p.route[p.routeLength] = RELAY_ID;
    p.hopRssi[p.routeLength++] = rssi;
    at = now + jitter(p.type == Type::Sos ? 100 : RELAY_FORWARD_DELAY_MS,
                      p.type == Type::Sos ? 300 : RELAY_FORWARD_DELAY_MS + RELAY_FORWARD_JITTER_MS);
  }
  seal(p);
  if (outgoing.put(p, at)) state = candidate;
}
}  // namespace
void setup() {
  Serial.begin(115200); randomSeed(esp_random());
#if defined(REAL_USE_INA219)
  Wire.begin(21, 22); Wire.setTimeOut(25);
  batteryMonitor.begin(millis(), "RELAY");
  batteryBoot = nextBootId("real_relay");
  if (!batteryBoot) Serial.println("BATTERY_BOOT_NVS_FAIL: own status disabled; forwarding still active");
  nextBatteryReport = millis() + 2000;
  Serial.printf("REAL_V2 RELAY R%u: INA219 -> base terminal; battery status every 30s\n", RELAY_ID);
#else
  Serial.printf("REAL_V2 RELAY R%u: GPS one-way; SOS priority; battery sensor not configured\n", RELAY_ID);
#endif
}
void loop() {
  const uint32_t now = millis();
#if defined(REAL_USE_INA219)
  batteryMonitor.poll(now);
#endif
  if (!radio.ready && due(now, nextInit)) {
    radio.begin(); nextInit = millis() + 10000;
    if (!radio.ready) Serial.println("RADIO_INIT_FAILED; retry in 10s");
  }
  radio.poll(now);
  Packet p; int16_t rssi;
  for (int budget = 8; budget-- && radio.decoder.pop(p, rssi);) handle(p, rssi, now);
#if defined(REAL_USE_INA219)
  reportOwnBattery(now);
#endif
  const Packet *next = outgoing.peek(now);
  if (next) {
    Packet tx = *next;
    ageRelayStatus(tx, outgoing.selectedAgeMs(now));
    if (radio.send(tx, now)) outgoing.sent();
  }
  if (due(now, nextStats)) {
    nextStats = now + 30000; radioStats(radio, outgoing.overflows);
    Serial.printf("CSV_RELAY_STATS,%u,%lu\n", RELAY_ID, static_cast<unsigned long>(dropped));
    Serial.printf("CSV_RELAY_BATTERY_STATS,%u,%lu,%lu\n", RELAY_ID,
        static_cast<unsigned long>(relayBatteryCache.dropped), static_cast<unsigned long>(relayBatteryCache.full));
  }
  delay(1);
}
