// GPS one-way forwarding; SOS event/retry and return ACK independent of GPS.
#include <esp_system.h>
#include "real_radio.h"
using namespace RealProtocol;
using namespace RealFirmware;
namespace {
Radio radio;
TxQueue outgoing;
RelayState nodes[MAX_NODE_ID + 1]{};
uint32_t nextInit = 0, nextStats = 0, dropped = 0;
void handle(Packet p, int16_t rssi, uint32_t now) {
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
  Serial.printf("REAL_V2 RELAY R%u: GPS one-way; SOS priority, TTL ACK flood\n", RELAY_ID);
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
    Serial.printf("CSV_RELAY_STATS,%u,%lu\n", RELAY_ID, static_cast<unsigned long>(dropped));
  }
  delay(1);
}
