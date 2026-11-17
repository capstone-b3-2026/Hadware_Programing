#pragma once
// Sensor-independent 1S Li-ion estimates. All percentages are estimates, not SOC
// readings supplied by INA219. No wall-clock/NVS continuity is claimed.
#include <math.h>
#include <stdint.h>

// Opt-in reference-cell curve; other firmware retains the generic starting curve.
#ifndef REAL_BATTERY_NCR18650B_REFERENCE
#define REAL_BATTERY_NCR18650B_REFERENCE 0
#endif
static_assert(REAL_BATTERY_NCR18650B_REFERENCE == 0 ||
              REAL_BATTERY_NCR18650B_REFERENCE == 1, "Invalid battery estimate profile");

namespace RealBattery {
enum class Method : uint8_t { Unknown, Voltage, Coulomb };
inline const char *methodName(Method m) {
  return m == Method::Coulomb ? "COULOMB_SESSION" :
         m == Method::Voltage ? "VOLTAGE_ESTIMATE" : "UNKNOWN";
}
inline float clamp(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }
inline uint8_t voltagePercent(float mv) {
  // Starting curve only. Load, chemistry, temperature and charging alter it.
#if REAL_BATTERY_NCR18650B_REFERENCE
  // Panasonic NCR18650B, datasheet v13.11 R1: 25C, 0.2C discharge curve.
  // Source: https://e2e.ti.com/cfs-file/__key/communityserver-discussions-components-files/196/Panasonic-NCR18650B-datasheet.pdf
  // Approximate graph readout: SOC=100*(1-Q/Qend), Qend about 3400mAh.
  // Knots rounded to 10mV; empty/full anchors 2.50/4.20V. Not raw lab data,
  // an OCV curve, a calibrated Hippo cell curve, or a hardware cutoff setting.
  const float voltage[] = {2500, 2670, 2830, 2940, 3020, 3080, 3240, 3380, 3470,
                           3530, 3600, 3690, 3780, 3870, 3990, 4040, 4200};
  const float percent[] = {0, 1, 2, 3, 4, 5, 10, 20, 30, 40, 50, 60, 70, 80, 90, 95, 100};
#else
  const float voltage[] = {3300, 3500, 3600, 3700, 3800, 3900, 4000, 4100, 4200};
  const float percent[] = {0, 10, 20, 40, 60, 75, 85, 95, 100};
#endif
  if (mv <= voltage[0]) return 0;
  for (unsigned i = 1; i < sizeof(voltage) / sizeof(voltage[0]); ++i)
    if (mv < voltage[i]) return static_cast<uint8_t>(lroundf(percent[i - 1] +
        (mv - voltage[i - 1]) * (percent[i] - percent[i - 1]) / (voltage[i] - voltage[i - 1])));
  return 100;
}
class Estimate {
 public:
  explicit Estimate(float capacityMah = 0, float chargeEfficiency = 1.0f)
      : capacity_(capacityMah), efficiency_(chargeEfficiency) {}
  bool sample(uint32_t now, float batteryMv, float dischargeMa) {
    if (!isfinite(batteryMv) || !isfinite(dischargeMa) || batteryMv < 2500 || batteryMv > 4500) {
      invalidate(); return false;
    }
    if (available_) {
      const uint32_t dt = now - lastAt_;  // works across millis wrap
      if (dt > MAX_GAP_MS) anchored_ = false;  // unobserved current: do not invent charge
      else if (dt) {
        // Split a zero crossing: don't cancel charging and discharging totals.
        const float hours = dt / 3600000.0f;
        float used = 0, added = 0;
        if (lastMa_ >= 0 && dischargeMa >= 0) used = (lastMa_ + dischargeMa) * 0.5f * hours;
        else if (lastMa_ <= 0 && dischargeMa <= 0) added = -(lastMa_ + dischargeMa) * 0.5f * hours;
        else {
          const float a = fabsf(lastMa_), b = fabsf(dischargeMa);
          const float first = a * a / (a + b) * 0.5f * hours;
          const float second = b * b / (a + b) * 0.5f * hours;
          used = lastMa_ > 0 ? first : second;
          added = lastMa_ < 0 ? first : second;
        }
        dischargedMah += used; chargedMah += added;
        if (anchored_) remainingMah_ = clamp(remainingMah_ - used + added * efficiency_, 0, capacity_);
      }
    }
    available_ = true; lastAt_ = now; lastMa_ = dischargeMa; mv_ = batteryMv;
    return true;
  }
  void invalidate() { available_ = false; anchored_ = false; }
  bool markFull(uint32_t now) {
    // Operator must ALSO verify charger completion. Voltage alone isn't proof.
    if (capacity_ <= 0 || !fresh(now) || mv_ < 4100 || mv_ > 4250) return false;
    anchored_ = true; remainingMah_ = capacity_; return true;
  }
  void reset() { invalidate(); dischargedMah = chargedMah = 0; remainingMah_ = 0; }
  bool fresh(uint32_t now) const { return available_ && now - lastAt_ <= MAX_GAP_MS; }
  uint8_t percent(uint32_t now) const {
    if (!fresh(now)) return 255;
    return method(now) == Method::Coulomb ?
        static_cast<uint8_t>(lroundf(clamp(remainingMah_ / capacity_ * 100, 0, 100))) : voltagePercent(mv_);
  }
  Method method(uint32_t now) const {
    return !fresh(now) ? Method::Unknown : anchored_ && capacity_ > 0 ? Method::Coulomb : Method::Voltage;
  }
  float dischargedMah = 0, chargedMah = 0;
  static constexpr uint32_t MAX_GAP_MS = 5000;
 private:
  const float capacity_, efficiency_;
  bool available_ = false, anchored_ = false;
  uint32_t lastAt_ = 0;
  float lastMa_ = 0, mv_ = 0, remainingMah_ = 0;
};
}  // namespace RealBattery
