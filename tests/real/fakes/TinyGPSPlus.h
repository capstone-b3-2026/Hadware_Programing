#pragma once
#include <stdint.h>
struct FakeGpsField {
  bool valid = false;
  uint32_t ageMs = UINT32_MAX;
  bool isValid() const { return valid; }
  uint32_t age() const { return ageMs; }
  double lat() const { return -6.9; }
  double lng() const { return 107.6; }
  double meters() const { return 100; }
  double kmph() const { return 1; }
  double value() const { return 8; }
  double year() const { return 2026; }
  double month() const { return 10; }
  double day() const { return 25; }
  double hour() const { return 12; }
  double minute() const { return 0; }
  double second() const { return 0; }
};
struct TinyGPSPlus {
  FakeGpsField location, altitude, speed, date, time, satellites, hdop;
  void encode(char) {}
  unsigned long charsProcessed() const { return 0; }
  unsigned long passedChecksum() const { return 0; }
  unsigned long failedChecksum() const { return 0; }
};
