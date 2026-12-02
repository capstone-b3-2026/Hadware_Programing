
#pragma once
// Storage-independent capture logic. Native tests use this exact implementation.
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "real_protocol.h"
#include "real_battery_math.h"
#ifdef RELAY_POWER_TEST_MODE
#include "relay_power_test.h"
#endif
#ifdef PORTABLE_TEST_LOG
#include "portable_test_log.h"
#endif

namespace RealBatteryLog {
constexpr uint16_t MAX_FILES = 64;
#ifndef REAL_BATTERY_LOG_INTERVAL_MS
#define REAL_BATTERY_LOG_INTERVAL_MS 60000UL
#endif
constexpr uint32_t PERIOD_MS = REAL_BATTERY_LOG_INTERVAL_MS;
static_assert(PERIOD_MS >= 10000 && PERIOD_MS <= 3600000, "Battery log interval must be 10 seconds..1 hour");
constexpr size_t RESERVE_BYTES = 65536;
constexpr const char *HEADER =
    "uptime_ms,elapsed_ms,event,role,state,voltage_v,current_mA,battery_pct,method,used_mAh,charged_mAh,gap_count"
#ifdef RELAY_POWER_TEST_MODE
    ",scenario,relay_id,batt_samples,batt_covered_ms,batt_breaks,batt_first_v,batt_last_v,batt_min_v,batt_max_v,"
    "batt_mean_v,batt_mean_ma,batt_out_wh,batt_in_wh,load_state,load_v,load_ma,load_samples,load_covered_ms,"
    "load_breaks,load_first_v,load_last_v,load_min_v,load_max_v,load_mean_v,load_mean_ma,load_out_wh,load_in_wh,"
    "rx_valid,rx_gps,forward_queued,forward_gps_queued,own_tx_queued,queue_overflow,rx_rejected,bad_frames,"
    "tx_errors,trace_lost,gps_queue_wait_sum_ms,gps_queue_wait_max_ms,aux_observed_ms,aux_low_ms,aux_transitions,aux_gap_count"
#endif
#ifdef PORTABLE_TEST_LOG
    ",node_id,boot_id,event_ms,press_ms,sos_event_id,sos_attempt,sos_active,gps_seq,gps_tx_ms,gps_flags,"
    "gps_age_ms,latitude,longitude,satellites,hdop,gps_utc,batt_out_wh,batt_in_wh,batt_covered_ms,batt_breaks,event_dropped"
#endif
    "\n";
struct Sample {
  RealProtocol::GaugeState state = RealProtocol::GaugeState::WarmingUp;
  RealBattery::Method method = RealBattery::Method::Unknown;
  uint32_t sampledAt = 0;
  float millivolts = 0, currentMa = 0, usedMah = 0, chargedMah = 0;
  uint8_t percent = RealProtocol::UNKNOWN_BATTERY;
#ifdef RELAY_POWER_TEST_MODE
  const RelayPowerTest::Metrics *power = nullptr;
#endif
#ifdef PORTABLE_TEST_LOG
  const PortableTest::Log *portable = nullptr;
  const PortableTest::Event *portableEvent = nullptr;
#endif
};
inline bool pathFor(uint16_t id, char *path, size_t capacity) {
  if (!id || id > MAX_FILES) return false;
  const int n = snprintf(path, capacity, "/battery_%03u.csv", id);
  return n > 0 && static_cast<size_t>(n) < capacity;
}
inline uint16_t parseId(const char *text) {
  if (!text || !*text) return 0;
  unsigned id = 0;
  for (unsigned n = 0; text[n]; ++n) {
    if (n >= 3 || text[n] < '0' || text[n] > '9') return 0;
    id = id * 10 + static_cast<unsigned>(text[n] - '0');
  }
  return id >= 1 && id <= MAX_FILES ? static_cast<uint16_t>(id) : 0;
}
// Reflected CRC-32, same initial/final XOR and polynomial as Python zlib.crc32.
inline uint32_t crcUpdate(uint32_t crc, const uint8_t *bytes, size_t length) {
  for (size_t i = 0; i < length; ++i) {
    crc ^= bytes[i];
    for (unsigned bit = 0; bit < 8; ++bit)
      crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320UL : 0);
  }
  return crc;
}
#ifdef RELAY_POWER_TEST_MODE
inline int energyCsv(char *out, size_t cap, const RelayPowerTest::Energy &e) {
  const auto covered = static_cast<unsigned long long>(e.coveredMs);
  if (!e.samples) return snprintf(out, cap, ",0,0,%lu,,,,,,,,", static_cast<unsigned long>(e.breaks));
  char avgV[20] = "", avgMa[24] = "", outWh[32] = "", inWh[32] = "";
  if (covered) {
    snprintf(avgV, sizeof(avgV), "%.4f", e.voltMs / covered);
    snprintf(avgMa, sizeof(avgMa), "%.4f", e.maMs / covered);
    snprintf(outWh, sizeof(outWh), "%.9f", e.outWh);
    snprintf(inWh, sizeof(inWh), "%.9f", e.inWh);
  }
  return snprintf(out, cap, ",%lu,%llu,%lu,%.3f,%.3f,%.3f,%.3f,%s,%s,%s,%s",
      static_cast<unsigned long>(e.samples), covered, static_cast<unsigned long>(e.breaks),
      e.firstV, e.lastV, e.minV, e.maxV, avgV, avgMa, outWh, inWh);
}

inline int powerCsv(char *out, size_t cap, const RelayPowerTest::Metrics &m) {
  int n = snprintf(out, cap, ",%s,%u", RelayPowerTest::modeName(), RELAY_ID);
  if (n < 0 || static_cast<size_t>(n) >= cap) return -1;
  int add = energyCsv(out + n, cap - n, m.battery);
  if (add < 0 || static_cast<size_t>(add) >= cap - n) return -1;
  n += add;
  char v[20] = "", i[24] = "";
  if (m.loadState == RealProtocol::GaugeState::Ok) {
    snprintf(v, sizeof(v), "%.3f", m.loadMv / 1000.0);
    snprintf(i, sizeof(i), "%.2f", static_cast<double>(m.loadMa));
  }
  add = snprintf(out + n, cap - n, ",%s,%s,%s",
      RealProtocol::gaugeStateName(m.loadState), v, i);
  if (add < 0 || static_cast<size_t>(add) >= cap - n) return -1;
  n += add;
  add = energyCsv(out + n, cap - n, m.load);
  if (add < 0 || static_cast<size_t>(add) >= cap - n) return -1;
  n += add;
  add = snprintf(out + n, cap - n,
      ",%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%llu,%lu,%llu,%llu,%lu,%lu\n",
      static_cast<unsigned long>(m.rx), static_cast<unsigned long>(m.rxGps),
      static_cast<unsigned long>(m.forwarded), static_cast<unsigned long>(m.forwardedGps),
      static_cast<unsigned long>(m.ownTx), static_cast<unsigned long>(m.queueOverflow),
      static_cast<unsigned long>(m.rejected), static_cast<unsigned long>(m.corrupt),
      static_cast<unsigned long>(m.txErrors), static_cast<unsigned long>(m.traceLost),
      static_cast<unsigned long long>(m.gpsWaitMs), static_cast<unsigned long>(m.gpsMaxWaitMs),
      static_cast<unsigned long long>(m.auxObservedMs), static_cast<unsigned long long>(m.auxLowMs),
      static_cast<unsigned long>(m.auxTransitions), static_cast<unsigned long>(m.auxGapCount));
  return add < 0 || static_cast<size_t>(add) >= cap - n ? -1 : n + add;
}
#endif

inline int csv(char *out, size_t capacity, uint32_t now, uint32_t elapsed,
               const char *event, const char *role, const Sample &s, uint32_t gaps) {
  char volts[20] = "", current[24] = "", percent[8] = "";
  if (s.state == RealProtocol::GaugeState::Ok) {
    snprintf(volts, sizeof(volts), "%.3f", s.millivolts / 1000.0);
    snprintf(current, sizeof(current), "%.2f", static_cast<double>(s.currentMa));
    if (s.percent <= 100) snprintf(percent, sizeof(percent), "%u", s.percent);
  }
  const int n = snprintf(out, capacity, "%lu,%lu,%s,%s,%s,%s,%s,%s,%s,%.4f,%.4f,%lu\n",
      static_cast<unsigned long>(now), static_cast<unsigned long>(elapsed), event, role,
      RealProtocol::gaugeStateName(s.state), volts, current, percent,
      RealBattery::methodName(s.method), static_cast<double>(s.usedMah),
      static_cast<double>(s.chargedMah), static_cast<unsigned long>(gaps));
#ifdef RELAY_POWER_TEST_MODE
  if (!s.power || n <= 0 || static_cast<size_t>(n) >= capacity) return -1;
  const int extra = powerCsv(out + n - 1, capacity - (n - 1), *s.power);
  return extra < 0 ? -1 : n - 1 + extra;
#elif defined(PORTABLE_TEST_LOG)
  if (!s.portable || n <= 0 || static_cast<size_t>(n) >= capacity) return -1;
  const size_t remain = capacity - (n - 1);
  const int extra = PortableTest::csv(out + n - 1, remain, *s.portable, s.portableEvent);
  return extra < 0 || static_cast<size_t>(extra) >= remain ? -1 : n - 1 + extra;
#else
  return n;
#endif
}

// Store: ready(), exists(id), freeBytes(), create(id,header), append(id,line).
// Every append must close/sync the file. Never delete/overwrite old sessions.
template<class Store> class Capture {
 public:
  explicit Capture(Store &store) : store_(store) {}
  bool active() const { return active_; }
  uint16_t id() const { return id_; }
  const char *error() const { return error_; }
  bool start(uint32_t now, const char *role, const Sample &sample) {
    if (active_) { error_ = "ACTIVE"; return false; }
    if (!store_.ready()) { error_ = "NOT_MOUNTED"; return false; }
    if (store_.freeBytes() < RESERVE_BYTES) { error_ = "STORAGE_FULL"; return false; }
    uint16_t candidate = 1;
    while (candidate <= MAX_FILES && store_.exists(candidate)) ++candidate;
    if (candidate > MAX_FILES) { error_ = "FILE_LIMIT"; return false; }
    if (!store_.create(candidate, HEADER)) { error_ = "WRITE_FAILED"; return false; }
    id_ = candidate; role_ = role; startedAt_ = now; gaps_ = 0;
    sawSample_ = gapOpen_ = false; active_ = true; error_ = "OK";
    return write(now, sample, "START");
  }
  void poll(uint32_t now, const Sample &sample) {
    if (!active_) return;
    bool newGap = false;
    const bool missing = sample.state == RealProtocol::GaugeState::Ok ?
        (sawSample_ ? sample.sampledAt - lastSampleAt_ : now - startedAt_) > RealBattery::Estimate::MAX_GAP_MS :
        sample.state != RealProtocol::GaugeState::WarmingUp ||
        now - startedAt_ > RealBattery::Estimate::MAX_GAP_MS;
    if (missing && !gapOpen_) {
      ++gaps_; gapOpen_ = true; newGap = true;
    }
    if (sample.state == RealProtocol::GaugeState::Ok) {
      sawSample_ = true; gapOpen_ = false; lastSampleAt_ = sample.sampledAt;
    }
    if (newGap || sample.state != lastState_ || sample.method != lastMethod_ ||
        now - lastWriteAt_ >= PERIOD_MS) write(now, sample, newGap ? "GAP" : "DATA");
  }
  void stop(uint32_t now, const Sample &sample) {
    if (active_) write(now, sample, "STOP");
    active_ = false;
  }
#ifdef PORTABLE_TEST_LOG
  void mark(uint32_t now, const Sample &sample) {
    if (!active_ || !sample.portableEvent) return;
    const uint32_t lastPeriodic = lastWriteAt_;
    write(now, sample, sample.portableEvent->label);
    lastWriteAt_ = lastPeriodic;
  }
#endif
 private:
  Store &store_;
  bool active_ = false, sawSample_ = false, gapOpen_ = false;
  uint16_t id_ = 0;
  uint32_t startedAt_ = 0, lastWriteAt_ = 0, lastSampleAt_ = 0, gaps_ = 0;
  const char *role_ = "?", *error_ = "IDLE";
  RealProtocol::GaugeState lastState_ = RealProtocol::GaugeState::Unknown;
  RealBattery::Method lastMethod_ = RealBattery::Method::Unknown;
  bool write(uint32_t now, const Sample &sample, const char *event) {
    const bool full = store_.freeBytes() < RESERVE_BYTES;
#if defined(RELAY_POWER_TEST_MODE) || defined(PORTABLE_TEST_LOG)
    char line[900];
#else
    char line[256];
#endif
    const int n = csv(line, sizeof(line), now, now - startedAt_,
                      full ? "STORAGE_FULL" : event, role_, sample, gaps_);
    if (n <= 0 || static_cast<size_t>(n) >= sizeof(line) || !store_.append(id_, line)) {
      active_ = false; error_ = "WRITE_FAILED"; return false;
    }
    lastState_ = sample.state; lastMethod_ = sample.method; lastWriteAt_ = now;
    if (full) { active_ = false; error_ = "STORAGE_FULL"; return false; }
    return true;
  }
};
}  // namespace RealBatteryLog
