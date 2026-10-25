#pragma once

// Wire v2 is ONLY for *_real. protocol.h (v1/optimized) is left unchanged.
// Little endian, fixed-size frames, CRC-16/CCITT-FALSE, no dynamic allocation.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace RealProtocol {
constexpr uint32_t MAGIC = 0x3241524cUL;  // bytes "LRA2"
constexpr uint8_t VERSION = 2;
constexpr uint8_t MAX_HOPS = 4;
constexpr uint16_t MAX_NODE_ID = 254;
constexpr int16_t UNKNOWN_RSSI = -32768;
constexpr uint8_t UNKNOWN_BATTERY = 255;
enum class Type : uint8_t { Gps = 1, Sos = 2, SosAck = 3, RelayStatus = 4 };
enum class GaugeState : uint8_t {
  Unknown = 0, Ok = 1, NoDevice = 2, IoError = 3, Invalid = 4, Stale = 5, WarmingUp = 6
};
enum GpsFlags : uint8_t {
  LocationValid = 1, DateValid = 2, TimeValid = 4,
  AltitudeValid = 8, SpeedValid = 16
};

#pragma pack(push, 1)
struct Packet {
  uint32_t magic;
  uint8_t version;
  Type type;
  uint16_t size;
  uint16_t nodeId;       // tracker ID for types 1..3; RELAY_ID for RelayStatus
  uint32_t bootId;       // persistent, increasing per source (tracker or relay)
  uint32_t sequence;     // GPS sequence; independent relay status sequence for type 4
  uint32_t eventId;      // independent SOS transition id (activate / clear)
  uint32_t attempt;      // retry id, same eventId; permits relay retries
  uint8_t sos;
  uint8_t batteryPct;
  uint8_t routeLength;
  uint8_t ackTtl;
  uint16_t route[MAX_HOPS];
  int16_t hopRssi[MAX_HOPS];  // RX at each forwarding relay, NOT SNR
  uint32_t trackerUptimeMs;
  int32_t latitudeE7, longitudeE7, altitudeCm;
  uint32_t gpsAgeMs;
  uint16_t speedCentiKph, hdopCenti, year;
  uint8_t month, day, hour, minute, second, satellites, gpsFlags;
  uint16_t crc;
};
#pragma pack(pop)
static_assert(sizeof(Packet) < 200, "One application frame must fit one E220 subpacket");
static_assert(sizeof(Packet) == 81, "Keep existing GPS/SOS wire v2 layout unchanged");

// RelayStatus uses the 8-byte tagged payload area otherwise occupied by GPS
// latitude/longitude. Access ONLY via these helpers; NEVER emit it as CSV_DATA.
#pragma pack(push, 1)
struct RelayBatteryData {
  uint16_t millivolts;
  GaugeState state;
  uint8_t reserved;
  uint32_t sampleAgeMs;
};
#pragma pack(pop)
static_assert(sizeof(RelayBatteryData) == 8, "Relay status payload must fit reserved tagged area");
inline RelayBatteryData relayBatteryData(const Packet &p) {
  RelayBatteryData data;
  memcpy(&data, reinterpret_cast<const uint8_t *>(&p) + offsetof(Packet, latitudeE7), sizeof(data));
  return data;
}
inline void setRelayBatteryData(Packet &p, const RelayBatteryData &data) {
  memcpy(reinterpret_cast<uint8_t *>(&p) + offsetof(Packet, latitudeE7), &data, sizeof(data));
}
inline const char *gaugeStateName(GaugeState state) {
  switch (state) {
    case GaugeState::Ok: return "OK";
    case GaugeState::NoDevice: return "NO_DEVICE";
    case GaugeState::IoError: return "IO_ERROR";
    case GaugeState::Invalid: return "INVALID";
    case GaugeState::Stale: return "STALE";
    case GaugeState::WarmingUp: return "WARMING_UP";
    default: return "UNKNOWN";
  }
}

inline uint16_t checksum(const uint8_t *data, size_t size) {
  uint16_t crc = 0xffff;
  for (size_t i = 0; i < size; ++i) {
    crc ^= static_cast<uint16_t>(data[i]) << 8;
    for (uint8_t b = 0; b < 8; ++b)
      crc = (crc & 0x8000) ? static_cast<uint16_t>((crc << 1) ^ 0x1021)
                           : static_cast<uint16_t>(crc << 1);
  }
  return crc;
}
inline void seal(Packet &p) {
  p.magic = MAGIC;
  p.version = VERSION;
  p.size = sizeof(Packet);
  p.crc = checksum(reinterpret_cast<const uint8_t *>(&p), offsetof(Packet, crc));
}
inline Packet makePacket(Type type, uint16_t node, uint32_t boot) {
  Packet p{};
  p.type = type; p.nodeId = node; p.bootId = boot;
  p.batteryPct = UNKNOWN_BATTERY;
  p.gpsAgeMs = UINT32_MAX;
  p.hdopCenti = UINT16_MAX;
  // Index directly: a range-for reference to a packed array is misaligned UB.
  for (uint8_t i = 0; i < MAX_HOPS; ++i) p.hopRssi[i] = UNKNOWN_RSSI;
  seal(p);
  return p;
}
inline bool containsRelay(const Packet &p, uint16_t id) {
  for (uint8_t i = 0; i < p.routeLength && i < MAX_HOPS; ++i)
    if (p.route[i] == id) return true;
  return false;
}
inline bool valid(const Packet &p) {
  if (p.magic != MAGIC || p.version != VERSION || p.size != sizeof(Packet) ||
      p.crc != checksum(reinterpret_cast<const uint8_t *>(&p), offsetof(Packet, crc)) ||
      p.nodeId == 0 || p.bootId == 0 ||
      p.routeLength > MAX_HOPS || p.ackTtl > MAX_HOPS || p.sos > 1 ||
      (p.batteryPct > 100 && p.batteryPct != UNKNOWN_BATTERY) ||
      (p.gpsFlags & ~31U)) return false;
  if (p.type != Type::Gps && p.type != Type::Sos && p.type != Type::SosAck &&
      p.type != Type::RelayStatus) return false;
  if (p.type == Type::RelayStatus) {
    const RelayBatteryData data = relayBatteryData(p);
    if (p.nodeId == UINT16_MAX || p.sos || p.gpsFlags || p.eventId || p.attempt || p.ackTtl ||
        data.reserved || static_cast<uint8_t>(data.state) > static_cast<uint8_t>(GaugeState::WarmingUp))
      return false;
    if (data.state == GaugeState::Ok) {
      if (p.batteryPct > 100 || data.millivolts < 2500 || data.millivolts > 4500 ||
          data.sampleAgeMs == UINT32_MAX) return false;
    } else if (p.batteryPct != UNKNOWN_BATTERY || data.millivolts != 0) return false;
  } else {
    if (p.nodeId > MAX_NODE_ID) return false;
    if ((p.type != Type::Gps || p.sos) && (!p.eventId || !p.attempt)) return false;
  }
  if (p.type != Type::RelayStatus && (p.gpsFlags & LocationValid) &&
      (p.latitudeE7 < -900000000 || p.latitudeE7 > 900000000 ||
       p.longitudeE7 < -1800000000 || p.longitudeE7 > 1800000000)) return false;
  if ((p.gpsFlags & DateValid) &&
      (p.year < 2024 || p.year > 2099 || p.month < 1 || p.month > 12 ||
       p.day < 1 || p.day > 31)) return false;
  if ((p.gpsFlags & TimeValid) && (p.hour > 23 || p.minute > 59 || p.second > 59))
    return false;
  for (uint8_t i = 0; i < p.routeLength; ++i) {
    if (!p.route[i]) return false;
    for (uint8_t j = 0; j < i; ++j) if (p.route[i] == p.route[j]) return false;
  }
  return true;
}
inline bool newer(uint32_t a, uint32_t b) { return static_cast<int32_t>(a - b) > 0; }
inline bool due(uint32_t now, uint32_t at) { return static_cast<int32_t>(now - at) >= 0; }

inline void ageRelayStatus(Packet &p, uint32_t elapsedMs, uint32_t maxAgeMs = 15000) {
  if (p.type != Type::RelayStatus) return;
  RelayBatteryData data = relayBatteryData(p);
  if (data.sampleAgeMs != UINT32_MAX) {
    const uint64_t age = static_cast<uint64_t>(data.sampleAgeMs) + elapsedMs;
    data.sampleAgeMs = age >= UINT32_MAX ? UINT32_MAX : static_cast<uint32_t>(age);
  }
  if (data.state == GaugeState::Ok && data.sampleAgeMs > maxAgeMs) {
    data.state = GaugeState::Stale; data.millivolts = 0; p.batteryPct = UNKNOWN_BATTERY;
  }
  setRelayBatteryData(p, data);
  seal(p);
}

// Persistent stream parser; never blocks, retains partial frames across loop().
// RSSI is an E220 trailer, not part of our CRC. If frames were coalesced by the
// modem, the next MAGIC is preserved and RSSI for the preceding frame is unknown.
class Decoder {
 public:
  uint32_t badFrames = 0, discardedBytes = 0, overflows = 0;
  void push(uint8_t b) {
    if (used_ == sizeof(buffer_)) { remove(1); ++overflows; }
    buffer_[used_++] = b;
  }
  size_t buffered() const { return used_; }
  bool pop(Packet &p, int16_t &rssi) {
    while (used_ >= 8) {
      uint32_t magic;
      uint16_t size;
      memcpy(&magic, buffer_, 4); memcpy(&size, buffer_ + 6, 2);
      if (magic != MAGIC || buffer_[4] != VERSION || size != sizeof(Packet)) {
        remove(1); ++discardedBytes; continue;
      }
      if (used_ < sizeof(Packet) + 1) return false;
      memcpy(&p, buffer_, sizeof(Packet));
      if (!valid(p)) { remove(1); ++badFrames; continue; }
      const uint8_t trailer = buffer_[sizeof(Packet)];
      const bool nextMagic = trailer == static_cast<uint8_t>(MAGIC);
      rssi = (!nextMagic && trailer >= 106 && trailer <= 226)
                 ? static_cast<int16_t>(trailer) - 256 : UNKNOWN_RSSI;
      remove(sizeof(Packet) + (nextMagic ? 0 : 1));
      return true;
    }
    return false;
  }
  void expirePartial() { discardedBytes += used_; used_ = 0; }
 private:
  uint8_t buffer_[512]{};
  size_t used_ = 0;
  void remove(size_t n) { memmove(buffer_, buffer_ + n, used_ - n); used_ -= n; }
};
}  // namespace RealProtocol
