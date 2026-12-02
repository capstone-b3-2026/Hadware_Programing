#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
constexpr int ESP_PARTITION_TYPE_DATA = 1, ESP_PARTITION_SUBTYPE_ANY = 255, ESP_OK = 0;
struct esp_partition_t { size_t size; };
static bool fakePartitionErased = false, fakePartitionReadFailure = false, fakePartitionMissing = false;
static esp_partition_t fakePartition{0x160000};
inline const esp_partition_t *esp_partition_find_first(int, int, const char *label) {
  return fakePartitionMissing || strcmp(label, "spiffs") ? nullptr : &fakePartition;
}
inline int esp_partition_read(const esp_partition_t *, size_t, void *data, size_t length) {
  if (fakePartitionReadFailure) return -1;
  memset(data, fakePartitionErased ? 0xff : 0, length); return ESP_OK;
}
