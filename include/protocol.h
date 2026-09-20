#pragma once

#include <Arduino.h>

namespace RadioProtocol {

constexpr uint32_t MAGIC = 0x4C524131UL;  // "LRA1"
constexpr uint8_t VERSION = 1;
constexpr uint8_t MAX_RELAY_HOPS = 4;

enum class PacketType : uint8_t {
  Data = 1,
  Ack = 2,
  Timing = 3,
};

enum GpsFlags : uint8_t {
  LocationValid = 1 << 0,
  DateValid = 1 << 1,
  TimeValid = 1 << 2,
  AltitudeValid = 1 << 3,
  SpeedValid = 1 << 4,
};

struct __attribute__((packed)) PacketHeader {
  uint32_t magic;
  uint8_t version;
  PacketType type;
  uint16_t totalSize;
};

struct __attribute__((packed)) DataPacket {
  PacketHeader header;
  uint16_t nodeId;
  uint32_t sequence;
  uint8_t routeLength;
  uint16_t route[MAX_RELAY_HOPS];
  uint32_t trackerUptimeMs;
  int32_t latitudeE7;
  int32_t longitudeE7;
  int32_t altitudeCm;
  uint32_t gpsAgeMs;
  uint16_t speedCentiKph;
  uint16_t hdopCenti;
  uint16_t year;
  uint8_t month;
  uint8_t day;
  uint8_t hour;
  uint8_t minute;
  uint8_t second;
  uint8_t satellites;
  uint8_t gpsFlags;
};

struct __attribute__((packed)) AckPacket {
  PacketHeader header;
  uint16_t nodeId;
  uint32_t sequence;
  uint8_t routeLength;
  int8_t nextRouteIndex;
  uint16_t route[MAX_RELAY_HOPS];
};

struct __attribute__((packed)) TimingPacket {
  PacketHeader header;
  uint16_t nodeId;
  uint32_t sequence;
  uint32_t roundTripTimeMs;
  uint8_t routeLength;
  uint8_t nextRouteIndex;
  uint16_t route[MAX_RELAY_HOPS];
};

template <typename T>
PacketHeader makeHeader(PacketType type) {
  return {MAGIC, VERSION, type, static_cast<uint16_t>(sizeof(T))};
}

inline bool validHeader(const PacketHeader &header, size_t receivedSize) {
  return header.magic == MAGIC && header.version == VERSION &&
         header.totalSize == receivedSize;
}

static_assert(sizeof(DataPacket) < 255, "Paket data terlalu besar untuk LoRa");

}  // namespace RadioProtocol
