#pragma once
#include <stdint.h>

namespace PowerMeasurement {
// Work with complete sample pairs. Sensor faults and long gaps break integration.
class Energy {
 public:
  void sample(uint32_t now, float mv, float ma) {
    const double volts = mv / 1000.0, powerMw = volts * ma;
    if (samples++ == 0) firstV = minV = maxV = volts;
    lastV = volts;
    if (volts < minV) minV = volts;
    if (volts > maxV) maxV = volts;
    const uint32_t dt = now - previousAt_;
    if (continuous_ && dt <= 500) {
      coveredMs += dt;
      voltMs += (previousV_ + volts) * dt / 2.0;
      maMs += (previousMa_ + ma) * dt / 2.0;
      // Split a sign change at the estimated zero crossing.
      const double previous = previousPowerMw_;
      if ((previous < 0 && powerMw > 0) || (previous > 0 && powerMw < 0)) {
        const double fraction = previous / (previous - powerMw);
        integrate(previous * fraction * dt / 2.0);
        integrate(powerMw * (1.0 - fraction) * dt / 2.0);
      } else {
        integrate((previous + powerMw) * dt / 2.0);
      }
    } else if (continuous_) {
      ++breaks;
    }
    continuous_ = true; previousAt_ = now; previousV_ = volts;
    previousMa_ = ma; previousPowerMw_ = powerMw;
  }
  void invalidate() {
    if (continuous_) ++breaks;
    continuous_ = false;
  }

  uint32_t samples = 0, breaks = 0;
  uint64_t coveredMs = 0;
  double firstV = 0, lastV = 0, minV = 0, maxV = 0;
  double voltMs = 0, maMs = 0, outWh = 0, inWh = 0;
 private:
  bool continuous_ = false;
  uint32_t previousAt_ = 0;
  double previousV_ = 0, previousMa_ = 0, previousPowerMw_ = 0;
  void integrate(double mwMs) {
    if (mwMs >= 0) outWh += mwMs / 3.6e9;
    else inWh -= mwMs / 3.6e9;
  }
};

}  // namespace PowerMeasurement
