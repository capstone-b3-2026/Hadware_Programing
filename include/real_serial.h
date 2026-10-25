#pragma once
#include <stdio.h>
#include "real_protocol.h"

namespace RealProtocol {
// First 18 fields MUST stay compatible with SiLacak; then battery_pct and sos.
// Used by firmware AND host contract tests, not a duplicate example formatter.
inline int formatCsvData(char *out, size_t capacity, const Packet &p,
                         const char *node, const char *route, uint32_t received,
                         int16_t rssi, uint32_t gap, uint32_t missing) {
  if (p.type != Type::Gps && p.type != Type::Sos) return -1;
  char utc[24] = "-", battery[8] = "-", signal[12] = "-", hdop[12] = "-";
  if ((p.gpsFlags & (DateValid | TimeValid)) == (DateValid | TimeValid))
    snprintf(utc, sizeof(utc), "%04u-%02u-%02uT%02u:%02u:%02uZ",
             p.year, p.month, p.day, p.hour, p.minute, p.second);
  if (p.batteryPct <= 100) snprintf(battery, sizeof(battery), "%u", p.batteryPct);
  if (rssi != UNKNOWN_RSSI) snprintf(signal, sizeof(signal), "%d", rssi);
  if (p.hdopCenti != UINT16_MAX) snprintf(hdop, sizeof(hdop), "%.2f", p.hdopCenti / 100.0);
  return snprintf(out, capacity,
      "CSV_DATA,%lu,%u,%s,%s,%u,%lu,%lu,%u,%s,%.7f,%.7f,%.2f,%.2f,%u,%s,%s,%lu,%lu,%s,%u\n",
      static_cast<unsigned long>(p.sequence), p.nodeId, node, route, p.routeLength,
      static_cast<unsigned long>(p.trackerUptimeMs), static_cast<unsigned long>(received),
      p.gpsFlags, utc, p.latitudeE7 / 1.0e7, p.longitudeE7 / 1.0e7,
      p.altitudeCm / 100.0, p.speedCentiKph / 100.0, p.satellites, hdop, signal,
      static_cast<unsigned long>(gap), static_cast<unsigned long>(missing), battery, p.sos);
}
// Separate prefix/schema: never pretend a relay is hiker H<RELAY_ID>.
inline int formatRelayBattery(char *out, size_t capacity, const Packet &p,
                              const char *route, uint32_t received, int16_t rssi) {
  if (p.type != Type::RelayStatus) return -1;
  const RelayBatteryData data = relayBatteryData(p);
  char battery[8] = "-", volts[12] = "-", age[16] = "-", signal[12] = "-";
  if (data.state == GaugeState::Ok) {
    snprintf(battery, sizeof(battery), "%u", p.batteryPct);
    snprintf(volts, sizeof(volts), "%.3f", data.millivolts / 1000.0);
  }
  if (data.sampleAgeMs != UINT32_MAX)
    snprintf(age, sizeof(age), "%lu", static_cast<unsigned long>(data.sampleAgeMs));
  if (rssi != UNKNOWN_RSSI) snprintf(signal, sizeof(signal), "%d", rssi);
  return snprintf(out, capacity,
      "CSV_RELAY_BATTERY,%u,%lu,%lu,%lu,%lu,%s,%s,%s,%s,%s,%u,%s\n",
      p.nodeId, static_cast<unsigned long>(p.bootId), static_cast<unsigned long>(p.sequence),
      static_cast<unsigned long>(p.trackerUptimeMs), static_cast<unsigned long>(received),
      battery, volts, gaugeStateName(data.state), age, route, p.routeLength, signal);
}
inline int formatRelayBatteryHuman(char *out, size_t capacity, const Packet &p,
                                   const char *route, int16_t rssi) {
  if (p.type != Type::RelayStatus) return -1;
  const RelayBatteryData data = relayBatteryData(p);
  char battery[8] = "-", volts[16] = "-", signal[16] = "-";
  if (data.state == GaugeState::Ok) {
    snprintf(battery, sizeof(battery), "%u%%", p.batteryPct);
    snprintf(volts, sizeof(volts), "%.3f V", data.millivolts / 1000.0);
  }
  if (rssi != UNKNOWN_RSSI) snprintf(signal, sizeof(signal), "%d dBm", rssi);
  return snprintf(out, capacity, "RELAY R%u | Baterai %s | Tegangan %s | %s | Jalur %s | RSSI %s\n",
                  p.nodeId, battery, volts, gaugeStateName(data.state), route, signal);
}
}  // namespace RealProtocol
