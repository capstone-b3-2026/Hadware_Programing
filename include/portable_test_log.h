#pragma once
#include <stddef.h>
#include <stdio.h>
#include "power_measurement.h"
#include "real_protocol.h"
#include "real_test_route.h"

#ifndef PORTABLE_TEST_EACH_GPS
#define PORTABLE_TEST_EACH_GPS 0
#endif

namespace PortableTest {
struct Gps {
  RealProtocol::Packet packet{};
  bool available = false, satsAvailable = false, hdopAvailable = false;
};

struct Event {
  const char *label = nullptr;
  uint32_t at = 0, pressAt = 0, id = 0, attempt = 0;
  bool hasPress = false, active = false;
  Gps gps;
};

struct Log {
  PowerMeasurement::Energy battery;
  Gps latest;
  uint32_t boot = 0, dropped = 0;
  Event events[12];
  uint8_t head = 0, size = 0;

  void push(const char *label, uint32_t at, bool active, uint32_t id = 0,
            uint32_t attempt = 0, bool hasPress = false, uint32_t pressAt = 0) {
    if (size == 12) { ++dropped; return; }
    Event &e = events[(head + size) % 12];
    e.label = label; e.at = at; e.active = active;
    e.id = id; e.attempt = attempt; e.hasPress = hasPress; e.pressAt = pressAt;
    e.gps = latest;
    ++size;
  }
  const Event *front() const { return size ? &events[head] : nullptr; }
  void pop() { head = (head + 1) % 12; --size; }
};

inline int csv(char *out, size_t cap, const Log &log, const Event *event) {
  const Gps &g = event ? event->gps : log.latest;
  const auto &p = g.packet;
  char at[16] = "", press[16] = "", id[16] = "", attempt[16] = "", active[2] = "";
  char seq[16] = "", flags[8] = "", fixAge[16] = "", lat[20] = "", lon[20] = "";
  char sat[8] = "", hdop[12] = "", utc[32] = "", gpsTx[16] = "", outWh[32] = "", inWh[32] = "";
  if (event) {
    snprintf(at, sizeof(at), "%lu", static_cast<unsigned long>(event->at));
    if (event->hasPress) snprintf(press, sizeof(press), "%lu", static_cast<unsigned long>(event->pressAt));
    if (event->id) snprintf(id, sizeof(id), "%lu", static_cast<unsigned long>(event->id));
    if (event->attempt) snprintf(attempt, sizeof(attempt), "%lu", static_cast<unsigned long>(event->attempt));
    active[0] = event->active ? '1' : '0';
  }
  if (g.available) {
    snprintf(seq, sizeof(seq), "%lu", static_cast<unsigned long>(p.sequence));
    snprintf(gpsTx, sizeof(gpsTx), "%lu", static_cast<unsigned long>(p.trackerUptimeMs));
    snprintf(flags, sizeof(flags), "%u", p.gpsFlags);
    if (p.gpsFlags & RealProtocol::LocationValid) {
      snprintf(fixAge, sizeof(fixAge), "%lu", static_cast<unsigned long>(p.gpsAgeMs));
      snprintf(lat, sizeof(lat), "%.7f", p.latitudeE7 / 1e7);
      snprintf(lon, sizeof(lon), "%.7f", p.longitudeE7 / 1e7);
    }
    if (g.satsAvailable) snprintf(sat, sizeof(sat), "%u", p.satellites);
    if (g.hdopAvailable) snprintf(hdop, sizeof(hdop), "%.2f", p.hdopCenti / 100.0);
    const uint8_t timeFlags = RealProtocol::DateValid | RealProtocol::TimeValid;
    if ((p.gpsFlags & timeFlags) == timeFlags)
      snprintf(utc, sizeof(utc), "%04u-%02u-%02uT%02u:%02u:%02uZ",
          p.year, p.month, p.day, p.hour, p.minute, p.second);
  }
  if (log.battery.coveredMs) {
    snprintf(outWh, sizeof(outWh), "%.9f", log.battery.outWh);
    snprintf(inWh, sizeof(inWh), "%.9f", log.battery.inWh);
  }
  return snprintf(out, cap,
      ",%u,%lu,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%llu,%lu,%lu\n",
      NODE_ID, static_cast<unsigned long>(log.boot),
      at, press, id, attempt, active, seq, gpsTx, flags, fixAge, lat, lon, sat, hdop, utc,
      outWh, inWh,
      static_cast<unsigned long long>(log.battery.coveredMs),
      static_cast<unsigned long>(log.battery.breaks), static_cast<unsigned long>(log.dropped));
}
}  // namespace PortableTest
