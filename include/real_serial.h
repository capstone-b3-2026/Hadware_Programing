#pragma once
#include <stdio.h>
#include "real_protocol.h"

namespace RealProtocol {
// First 18 fields MUST stay compatible with SiLacak; then battery_pct and sos.
// Used by firmware AND host contract tests, not a duplicate example formatter.
inline int formatCsvData(char *out, size_t capacity, const Packet &p,
                         const char *node, const char *route, uint32_t received,
                         int16_t rssi, uint32_t gap, uint32_t missing) {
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
}  // namespace RealProtocol
