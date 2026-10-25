#pragma once
#include <stdint.h>
#include <stddef.h>
static uint32_t fakeBootCounter = 0;
static bool fakeStorageFailure = false;
class Preferences {
 public:
  bool begin(const char *, bool) { return !fakeStorageFailure; }
  uint32_t getUInt(const char *, uint32_t) { return fakeBootCounter; }
  size_t putUInt(const char *, uint32_t value) {
    if (fakeStorageFailure) return 0;
    fakeBootCounter = value; return sizeof(value);
  }
  void end() {}
};
