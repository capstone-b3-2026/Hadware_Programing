// Exercise the actual base dispatcher, including the direct-before-relay race.
#include <stdlib.h>
#include "../../src/base_real.cpp"
static unsigned assertions = 0;
#define CHECK(c) do { ++assertions; if (!(c)) { \
  fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); exit(1); } } while (0)

static Packet throughRelay(Packet p, uint16_t id = 101) {
  p.routeLength = 1; p.route[0] = id; p.hopRssi[0] = -85; seal(p); return p;
}

int main() {
  CHECK(RealTestRoute::REQUIRED_RELAY == 101);
  setup(); CHECK(strstr(Serial.output, "TEST_ROUTE_REQUIRED,R101")); Serial.clear();
  Packet gps = makePacket(Type::Gps, 1, 7); gps.sequence = 5; seal(gps);
  handle(gps, -40, 1000);
  CHECK(nodes[1].cursor.boot == 0); CHECK(!nodes[1].cached);
  CHECK(outgoing.empty()); CHECK(rejectedRoute == 1);
  CHECK(!strstr(Serial.output, "CSV_DATA")); CHECK(!strstr(Serial.output, "CSV_BOOT"));
  handle(throughRelay(gps, 102), -50, 1050);
  CHECK(nodes[1].cursor.boot == 0); CHECK(rejectedRoute == 2);
  Serial.clear(); handle(throughRelay(gps), -90, 1100);
  CHECK(nodes[1].cached && nodes[1].cursor.sequence == 5);
  CHECK(strstr(Serial.output, "CSV_LINK,1,7,5,R101:-85"));
  CHECK(strstr(Serial.output, "CSV_DATA,5,1,")); CHECK(lateGps == 0);
  // An unrelayed packet from a newer boot must not invalidate accepted data.
  Packet newer = gps; newer.bootId = 8; seal(newer); handle(newer, -40, 1200);
  CHECK(nodes[1].cursor.boot == 7); CHECK(nodes[1].cursor.sequence == 5);
  Packet sos = makePacket(Type::Sos, 2, 9);
  sos.eventId = 1; sos.attempt = 1; sos.sos = 1; seal(sos);
  Serial.clear(); handle(sos, -40, 2000);
  CHECK(!nodes[2].cached && nodes[2].cursor.boot == 0);
  CHECK(outgoing.empty()); CHECK(!strstr(Serial.output, "CSV_SOS"));
  Serial.clear(); handle(throughRelay(sos), -90, 2100);
  CHECK(nodes[2].cursor.sos == 1); CHECK(strstr(Serial.output, "BASE_RECEIVED"));
  const Packet *ack = outgoing.peek(3000);
  CHECK(ack && valid(*ack) && ack->type == Type::SosAck);
  CHECK(ack->routeLength == 1 && ack->route[0] == 101 && ack->ackTtl == MAX_HOPS);
  CHECK(!RealTestRoute::acceptsAck(*ack));  // direct return from base is disallowed
  Packet relayedAck = *ack; --relayedAck.ackTtl; seal(relayedAck);
  CHECK(RealTestRoute::acceptsAck(relayedAck)); outgoing.sent();
  // A retransmitted SOS through the relay is still ACKed after acceptance.
  sos.attempt = 2; seal(sos); Serial.clear(); handle(throughRelay(sos), -90, 3200);
  ack = outgoing.peek(4000); CHECK(ack && ack->attempt == 2);
  CHECK(sosDuplicates == 1); CHECK(!strstr(Serial.output, "CSV_DATA"));
  // Direct-only retries never receive even a duplicate ACK.
  outgoing.sent(); handle(sos, -40, 4100); CHECK(outgoing.empty());
  // The policy is for tracker traffic; own relay battery reports remain usable.
  CHECK(RealTestRoute::acceptsAtBase(makePacket(Type::RelayStatus, 101, 1)));
  printf("PASS %u assertions; actual base rejects direct GPS/SOS before state and ACK\n", assertions);
}
