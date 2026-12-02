#include <stdlib.h>
#include "../../src/pendaki_real_ina219.cpp"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); return 1; } } while (0)

static void advance(uint32_t until) {
  for (; fakeMillis <= until; fakeMillis += 9) loop();
}

int main() {
  LittleFS.format();
  fakeInputPin = REAL_SOS_BUTTON_PIN;
  setup();
  CHECK(batteryMonitor.logActive() && bootId == 1);
  CHECK(batteryMonitor.portable.boot == bootId);
  advance(1050);
  CHECK(sequence == 1 && !(batteryMonitor.portable.latest.packet.gpsFlags & LocationValid));
  Serial.feed("TEST SYNC 123\n");
  advance(1090);
  CHECK(strstr(Serial.output, "CSV_PORTABLE_CLOCK,123,1,1,"));
  char policy[96];
  snprintf(policy, sizeof(policy), "CSV_PORTABLE_ROUTE_POLICY,123,1,1,%u", RealTestRoute::REQUIRED_RELAY);
  CHECK(strstr(Serial.output, policy));

  const uint32_t pressAt = fakeMillis;
  fakeInputLevel = LOW;
  advance(pressAt + 1150);
  CHECK(sos.active && sos.event == 1 && sos.attempt == 1);
  CHECK(sosPressKnown && sosPressAt == pressAt);
  fakeInputLevel = HIGH;
  Packet ack = makePacket(Type::SosAck, NODE_ID, bootId);
  ack.ackTtl = MAX_HOPS;
  ack.sos = 1;
  ack.eventId = 1;
  ack.attempt = 1;
  seal(ack);
  CHECK(valid(ack));
  memcpy(radio.uart.rx, &ack, sizeof(ack));
  radio.uart.rx[sizeof(ack)] = 212;
  radio.uart.rxEnd = sizeof(ack) + 1;
  advance(pressAt + 1260);
  if (RealTestRoute::REQUIRED_RELAY) {
    CHECK(!sos.confirmed && sos.pending);  // direct base ACK must not stop retries
    CHECK(!strstr(Serial.output, "CSV_PORTABLE_EVENT,SOS_ACK,"));
    ack.routeLength = 1; ack.route[0] = RealTestRoute::REQUIRED_RELAY; seal(ack);
    // A base ACK can carry the outbound route while still returning directly.
    memcpy(radio.uart.rx, &ack, sizeof(ack));
    radio.uart.rx[sizeof(ack)] = 212;
    radio.uart.rxAt = 0; radio.uart.rxEnd = sizeof(ack) + 1;
    advance(pressAt + 1300); CHECK(!sos.confirmed && sos.pending);
    --ack.ackTtl; ack.route[0] = 102; seal(ack);
    memcpy(radio.uart.rx, &ack, sizeof(ack));
    radio.uart.rx[sizeof(ack)] = 212;
    radio.uart.rxAt = 0; radio.uart.rxEnd = sizeof(ack) + 1;
    advance(pressAt + 1340); CHECK(!sos.confirmed && sos.pending);
    ack.route[0] = RealTestRoute::REQUIRED_RELAY; seal(ack);
    memcpy(radio.uart.rx, &ack, sizeof(ack));
    radio.uart.rx[sizeof(ack)] = 212;
    radio.uart.rxAt = 0; radio.uart.rxEnd = sizeof(ack) + 1;
    advance(pressAt + 1380);
  }
  CHECK(sos.confirmed && !sos.pending);
  CHECK(strstr(Serial.output, "CSV_PORTABLE_EVENT,SOS_ACK,1,1,"));

  gps.location.valid = true; gps.location.ageMs = 50;
  gps.satellites.valid = true; gps.satellites.ageMs = 50;
  gps.date.valid = true; gps.date.ageMs = 50;
  gps.time.valid = true; gps.time.ageMs = 50;
  // Reschedule one GPS packet to exercise the fresh-location fields before stop.
  nextGpsAt = fakeMillis;
  advance(fakeMillis + 350);
  CHECK(sequence == 2 && (batteryMonitor.portable.latest.packet.gpsFlags & LocationValid));
  Serial.feed("LOG STOP\n");
  advance(fakeMillis + 30);
  CHECK(!batteryMonitor.logActive() && !batteryMonitor.portable.dropped);
  CHECK(batteryMonitor.portable.battery.coveredMs > 0);
  const auto &file = fakeFlashFiles[1];
  CHECK(fwrite(file.data, 1, file.length, stdout) == file.length);
}
