#pragma once
#include "real_protocol.h"

// Test-only policy. Zero preserves the operational direct-or-relayed behavior.
#ifndef REAL_TEST_REQUIRED_RELAY_ID
#define REAL_TEST_REQUIRED_RELAY_ID 0
#endif
static_assert(REAL_TEST_REQUIRED_RELAY_ID >= 0 && REAL_TEST_REQUIRED_RELAY_ID < 65535,
              "Test relay ID must be 1..65534, or 0 to disable the policy");

namespace RealTestRoute {
constexpr uint16_t REQUIRED_RELAY = REAL_TEST_REQUIRED_RELAY_ID;

inline bool acceptsAtBase(const RealProtocol::Packet &p) {
  if (!REQUIRED_RELAY || (p.type != RealProtocol::Type::Gps &&
                          p.type != RealProtocol::Type::Sos)) return true;
  return RealProtocol::containsRelay(p, REQUIRED_RELAY);
}

inline bool acceptsAck(const RealProtocol::Packet &p) {
  if (!REQUIRED_RELAY) return true;
  // Base copies the outbound route into its ACK. The route alone therefore
  // does NOT prove a relayed return: at least one relay must decrement ackTtl.
  return p.type == RealProtocol::Type::SosAck &&
         RealProtocol::containsRelay(p, REQUIRED_RELAY) &&
         p.ackTtl < RealProtocol::MAX_HOPS;
}
}  // namespace RealTestRoute
