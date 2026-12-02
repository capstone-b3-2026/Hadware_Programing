#pragma once
#include "Arduino.h"
#include "esp_partition.h"
#define FILE_READ "r"
#define FILE_WRITE "w"
#define FILE_APPEND "a"
struct FakeFlashFile {
  bool exists = false;
  size_t length = 0;
  uint8_t data[4096]{};
};
static FakeFlashFile fakeFlashFiles[65];
static bool fakeFlashValid = false, fakeFlashMounted = false;
static bool fakeFlashWriteFails = false, fakeFlashReadFails = false;
static size_t fakeFlashUsedExtra = 0;
static unsigned fakeFlashFormatCount = 0;
class File {
 public:
  File() = default;
  File(unsigned id, size_t at = 0) : id_(id), at_(at) {}
  explicit operator bool() const { return id_ && fakeFlashMounted && fakeFlashFiles[id_].exists; }
  size_t size() const { return *this ? fakeFlashFiles[id_].length : 0; }
  size_t write(const uint8_t *bytes, size_t length) {
    if (!*this || fakeFlashWriteFails || at_ + length > sizeof(fakeFlashFiles[id_].data)) return 0;
    auto &file = fakeFlashFiles[id_]; memcpy(file.data + at_, bytes, length); at_ += length;
    if (at_ > file.length) file.length = at_;
    return length;
  }
  size_t read(uint8_t *bytes, size_t length) {
    if (!*this || fakeFlashReadFails) return 0;
    const auto &file = fakeFlashFiles[id_];
    if (length > file.length - at_) length = file.length - at_;
    memcpy(bytes, file.data + at_, length); at_ += length; return length;
  }
  void flush() {}
  void close() { id_ = 0; }
 private:
  unsigned id_ = 0;
  size_t at_ = 0;
};
class FakeLittleFS {
 public:
  bool begin(bool) { fakeFlashMounted = fakeFlashValid; return fakeFlashMounted; }
  void end() { fakeFlashMounted = false; }
  bool format() {
    ++fakeFlashFormatCount;
    for (auto &file : fakeFlashFiles) { file.exists = false; file.length = 0; }
    fakeFlashValid = true; fakeFlashUsedExtra = 0; fakePartitionErased = false; return true;
  }
  size_t totalBytes() { return 0x160000; }
  size_t usedBytes() {
    size_t total = fakeFlashUsedExtra;
    for (const auto &file : fakeFlashFiles) if (file.exists) total += file.length;
    return total;
  }
  bool exists(const char *path) { const unsigned id = parse(path); return id && fakeFlashFiles[id].exists; }
  bool remove(const char *path) {
    const unsigned id = parse(path);
    if (!id || !fakeFlashFiles[id].exists) return false;
    fakeFlashFiles[id].exists = false; return true;
  }
  File open(const char *path, const char *mode) {
    const unsigned id = parse(path);
    if (!fakeFlashMounted || !id) return File();
    auto &file = fakeFlashFiles[id];
    if (!strcmp(mode, FILE_WRITE)) { file.exists = true; file.length = 0; }
    else if (!file.exists) return File();
    return File(id, !strcmp(mode, FILE_APPEND) ? file.length : 0);
  }
 private:
  unsigned parse(const char *path) {
    unsigned id = 0; char tail = 0;
    return sscanf(path, "/battery_%u.csv%c", &id, &tail) == 1 && id >= 1 && id <= 64 ? id : 0;
  }
};
static FakeLittleFS LittleFS;
