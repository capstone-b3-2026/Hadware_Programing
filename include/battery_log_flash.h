#pragma once
// Opt-in INA219 logger. Wi-Fi/Bluetooth remain off; retrieval uses USB serial.
#include <LittleFS.h>
#include <esp_partition.h>
#include "battery_log.h"

namespace RealBatteryLog {
class FlashStore {
 public:
  bool begin() {
    mounted_ = LittleFS.begin(false);
    // Initialize a NEW partition only after reading every byte as erased 0xff.
    // A failed mount on nonempty/unreadable media must never erase old sessions.
    if (!mounted_ && partitionErased()) {
      Serial.println("BAT_LOG_INIT_EMPTY: preparing verified-empty filesystem");
      if (LittleFS.format()) mounted_ = LittleFS.begin(false);
    }
    return mounted_;
  }
  bool ready() const { return mounted_; }
  size_t freeBytes() {
    const size_t total = LittleFS.totalBytes(), used = LittleFS.usedBytes();
    return used <= total ? total - used : 0;
  }
  bool exists(uint16_t id) {
    char path[24]; return pathFor(id, path, sizeof(path)) && LittleFS.exists(path);
  }
  bool create(uint16_t id, const char *header) {
    if (!mounted_ || exists(id)) return false;
    return write(id, header, FILE_WRITE);
  }
  bool append(uint16_t id, const char *line) { return write(id, line, FILE_APPEND); }
  File open(uint16_t id) {
    char path[24];
    if (!mounted_ || !pathFor(id, path, sizeof(path))) return File();
    return LittleFS.open(path, FILE_READ);
  }
  bool eraseFile(uint16_t id) {
    char path[24];
    return mounted_ && pathFor(id, path, sizeof(path)) && LittleFS.remove(path);
  }
  bool formatErase() {
    LittleFS.end(); mounted_ = false;
    return LittleFS.format() && begin();
  }
 private:
  bool mounted_ = false;
  bool partitionErased() {
    const esp_partition_t *partition = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "spiffs");
    if (!partition || !partition->size) return false;
    uint8_t bytes[256];
    for (size_t offset = 0; offset < partition->size; offset += sizeof(bytes)) {
      const size_t length = partition->size - offset < sizeof(bytes) ? partition->size - offset : sizeof(bytes);
      if (esp_partition_read(partition, offset, bytes, length) != ESP_OK) return false;
      for (size_t i = 0; i < length; ++i) if (bytes[i] != 0xff) return false;
    }
    return true;
  }
  bool write(uint16_t id, const char *line, const char *mode) {
    char path[24];
    if (!mounted_ || !pathFor(id, path, sizeof(path))) return false;
    File file = LittleFS.open(path, mode);
    if (!file) return false;
    const size_t length = strlen(line);
    const size_t written = file.write(reinterpret_cast<const uint8_t *>(line), length);
    file.flush(); file.close();
    return written == length;
  }
};

class FlashLogger {
 public:
  FlashLogger() : capture_(store_) {}
  void begin(uint32_t now, const char *role, const Sample &sample) {
    role_ = role;
    if (!store_.begin()) {
      Serial.println("BAT_LOG_ERROR,NOT_MOUNTED: nonempty/unreadable filesystem preserved"); return;
    }
    Serial.println("BAT_LOG_AUTO_START: new file each boot, power source UNKNOWN (including USB)");
    start(now, sample);
  }
  bool active() const { return capture_.active(); }
  uint16_t id() const { return capture_.id(); }
  bool busy() const { return capture_.active() || exporting_; }
  void poll(uint32_t now, const Sample &sample) {
    const bool wasActive = capture_.active();
    capture_.poll(now, sample);
    if (wasActive && !capture_.active()) Serial.printf("BAT_LOG_ERROR,%s\n", capture_.error());
    exportChunk();
  }
#ifdef PORTABLE_TEST_LOG
  void mark(uint32_t now, const Sample &sample) {
    if (!capture_.active()) return;
    capture_.mark(now, sample);
    if (!capture_.active()) Serial.printf("BAT_LOG_ERROR,%s\n", capture_.error());
  }
#endif
  bool command(const char *text, uint32_t now, const Sample &sample) {
    if (strncmp(text, "LOG ", 4)) return false;
    if (!strcmp(text, "LOG HELP")) {
      Serial.println("LOG STATUS | LOG LIST | LOG STOP | LOG READ <1..64> | LOG DELETE <id> | LOG FORMAT ERASE; capture starts each boot");
    } else if (!strcmp(text, "LOG STATUS")) {
      Serial.printf("BAT_LOG_STATUS,mounted=%u,active=%u,id=%u,auto_start=1,free_bytes=%lu,period_ms=%lu\n",
          store_.ready(), capture_.active(), capture_.id(),
          static_cast<unsigned long>(store_.ready() ? store_.freeBytes() : 0),
          static_cast<unsigned long>(PERIOD_MS));
    } else if (!strcmp(text, "LOG LIST")) {
      Serial.println("BAT_LOG_LIST_BEGIN");
      if (!store_.ready()) Serial.println("BAT_LOG_ERROR,NOT_MOUNTED");
      else for (uint16_t id = 1; id <= MAX_FILES; ++id) {
        File file = store_.open(id);
        if (file) {
          Serial.printf("BAT_LOG_FILE,%u,%lu,%u\n", id, static_cast<unsigned long>(file.size()),
              capture_.active() && capture_.id() == id);
          file.close();
        }
      }
      Serial.println("BAT_LOG_LIST_END");
    } else if (!strcmp(text, "LOG ARM") || !strcmp(text, "LOG DISARM")) {
      Serial.println("BAT_LOG_AUTO_START: ARM/DISARM no longer needed; LOG STOP pauses until next boot");
    } else if (!strcmp(text, "LOG STOP")) {
      capture_.stop(now, sample);
      Serial.printf("BAT_LOG_STOPPED,%u,%s\n", capture_.id(), capture_.error());
    } else if (!strncmp(text, "LOG READ ", 9)) {
      const uint16_t id = parseId(text + 9);
      if (busy()) Serial.println("BAT_LOG_ERROR,BUSY: LOG STOP before downloading");
      else if (!id) Serial.println("BAT_LOG_ERROR,BAD_ID");
      else {
        export_ = store_.open(id);
        if (!export_) Serial.println("BAT_LOG_ERROR,NO_FILE");
        else {
          exportId_ = id; offset_ = 0; size_ = export_.size(); crc_ = 0xffffffffUL;
          exporting_ = true; lastExportAt_ = millis();
          Serial.printf("BAT_LOG_BEGIN,%u,%lu\n", id, static_cast<unsigned long>(size_));
        }
      }
    } else if (!strncmp(text, "LOG DELETE ", 11)) {
      const uint16_t id = parseId(text + 11);
      if (busy()) Serial.println("BAT_LOG_ERROR,BUSY");
      else Serial.println(id && store_.eraseFile(id) ? "BAT_LOG_DELETED" : "BAT_LOG_ERROR,DELETE_FAILED");
    } else if (!strcmp(text, "LOG FORMAT ERASE")) {
      if (busy()) Serial.println("BAT_LOG_ERROR,BUSY");
      else Serial.println(store_.formatErase() ? "BAT_LOG_FORMATTED" : "BAT_LOG_ERROR,FORMAT_FAILED");
    } else Serial.println("BAT_LOG_ERROR,UNKNOWN_COMMAND: LOG HELP");
    return true;
  }
 private:
  FlashStore store_;
  Capture<FlashStore> capture_;
  const char *role_ = "?";
  File export_;
  bool exporting_ = false;
  uint16_t exportId_ = 0;
  uint32_t offset_ = 0, size_ = 0, crc_ = 0xffffffffUL, lastExportAt_ = 0;
  void start(uint32_t now, const Sample &sample) {
    if (capture_.start(now, role_, sample))
      Serial.printf("BAT_LOG_STARTED,%u,period_ms=%lu\n", capture_.id(), static_cast<unsigned long>(PERIOD_MS));
    else Serial.printf("BAT_LOG_ERROR,%s\n", capture_.error());
  }
  void exportChunk() {
    if (!exporting_) return;
    if (millis() - lastExportAt_ > 30000) {
      export_.close(); exporting_ = false; Serial.println("BAT_LOG_ERROR,EXPORT_TIMEOUT"); return;
    }
    // One small framed line per loop; GPS/radio keep getting CPU time.
    if (Serial.availableForWrite() < 110) return;
    if (offset_ == size_) {
      export_.close(); exporting_ = false;
      Serial.printf("BAT_LOG_END,%u,%lu,%08lx\n", exportId_,
          static_cast<unsigned long>(size_), static_cast<unsigned long>(crc_ ^ 0xffffffffUL));
      return;
    }
    uint8_t bytes[32]; char hex[65];
    const size_t wanted = size_ - offset_ < sizeof(bytes) ? size_ - offset_ : sizeof(bytes);
    const size_t got = export_.read(bytes, wanted);
    if (got != wanted) {
      export_.close(); exporting_ = false; Serial.println("BAT_LOG_ERROR,READ_FAILED"); return;
    }
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < got; ++i) { hex[i * 2] = digits[bytes[i] >> 4]; hex[i * 2 + 1] = digits[bytes[i] & 15]; }
    hex[got * 2] = 0; crc_ = crcUpdate(crc_, bytes, got);
    Serial.printf("BAT_LOG_CHUNK,%u,%lu,%s\n", exportId_, static_cast<unsigned long>(offset_), hex);
    offset_ += got; lastExportAt_ = millis();
  }
};
}  // namespace RealBatteryLog
