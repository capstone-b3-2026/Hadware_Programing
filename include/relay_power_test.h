#pragma once
#include <stdint.h>
#include <stdio.h>
#include "real_protocol.h"
#include "power_measurement.h"

namespace RelayPowerTest {
using RealProtocol::GaugeState;

enum Mode { Rx = 1, Forward, Battery, Solar };
constexpr int MODE = RELAY_POWER_TEST_MODE;
static_assert(MODE >= Rx && MODE <= Solar, "Select one relay power test mode");
constexpr bool MEASURE_LOAD = MODE == Forward || MODE == Solar;
inline const char *modeName() {
  switch (MODE) {
    case Rx: return "RX";
    case Forward: return "FORWARD";
    case Battery: return "BATTERY";
    default: return "SOLAR";
  }
}

using PowerMeasurement::Energy;

struct Metrics {
  Energy battery, load;
  GaugeState loadState = MEASURE_LOAD ? GaugeState::WarmingUp : GaugeState::Unknown;
  float loadMv = 0, loadMa = 0;
  uint32_t rx = 0, rxGps = 0, forwarded = 0, forwardedGps = 0, ownTx = 0;
  uint32_t queueOverflow = 0, rejected = 0, corrupt = 0, txErrors = 0, traceLost = 0;
  uint32_t gpsMaxWaitMs = 0, auxTransitions = 0, auxGapCount = 0;
  uint64_t gpsWaitMs = 0, auxObservedMs = 0, auxLowMs = 0;
  bool auxReady = false, auxLow = false;
  uint32_t auxAt = 0;

  void observeAux(uint32_t now, bool low) {
    if (auxReady) {
      const uint32_t dt = now - auxAt;
      if (dt <= 25) {
        auxObservedMs += dt;
        if (auxLow) auxLowMs += dt;
      } else {
        ++auxGapCount;
      }
      if (auxLow != low) ++auxTransitions;
    }
    auxReady = true; auxAt = now; auxLow = low;
  }
};
}  // namespace RelayPowerTest
