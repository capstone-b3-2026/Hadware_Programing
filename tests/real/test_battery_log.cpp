#include <stdlib.h>
#include "battery_log_flash.h"
using namespace RealBatteryLog;
static int assertions = 0;
#define CHECK(c) do { ++assertions; if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); exit(1); } } while (0)
static Sample good(uint32_t at, float used = 0) {
  Sample sample;
  sample.state = RealProtocol::GaugeState::Ok; sample.method = RealBattery::Method::Voltage;
  sample.sampledAt = at; sample.millivolts = 4000; sample.currentMa = 100;
  sample.percent = 90; sample.usedMah = used; return sample;
}
static void resetFlash() {
  LittleFS.format(); LittleFS.begin(false);
  fakeFlashWriteFails = fakeFlashReadFails = false;
  fakePartitionReadFailure = fakePartitionMissing = false;
  Serial.clear(); fakeMillis = 0;
}
static bool contains(unsigned id, const char *needle) {
  auto &file = fakeFlashFiles[id];
  file.data[file.length] = 0;
  return strstr(reinterpret_cast<const char *>(file.data), needle) != nullptr;
}
void captureTests() {
  resetFlash(); FlashStore store; CHECK(store.begin());
  Capture<FlashStore> capture(store); Sample warming;
  CHECK(capture.start(100, "PORTABLE", warming)); CHECK(capture.id() == 1);
  CHECK(contains(1, "100,0,START,PORTABLE,WARMING_UP,,,,UNKNOWN,0.0000,0.0000,0"));
  const size_t startSize = fakeFlashFiles[1].length;
  capture.poll(170, good(170)); CHECK(fakeFlashFiles[1].length > startSize);
  size_t size = fakeFlashFiles[1].length;
  for (uint32_t at = 270; at < 60170; at += 100) capture.poll(at, good(at, 0.01f));
  CHECK(fakeFlashFiles[1].length == size);  // sensor still sampled; no 10Hz flash writes
  capture.poll(60170, good(60170, 0.8f)); CHECK(fakeFlashFiles[1].length > size);
  capture.poll(67000, good(67000, 0.8f));
  CHECK(contains(1, "67000,66900,GAP,PORTABLE,OK,4.000,100.00,90,VOLTAGE_ESTIMATE,0.8000,0.0000,1"));
  Sample error; error.state = RealProtocol::GaugeState::IoError; error.usedMah = 0.8f;
  capture.poll(67100, error); size = fakeFlashFiles[1].length;
  capture.poll(67200, error); CHECK(fakeFlashFiles[1].length == size);
  CHECK(contains(1, ",IO_ERROR,,,,UNKNOWN,0.8000,0.0000,2"));
  capture.poll(77000, good(77000, 0.8f)); capture.stop(77100, good(77100, 0.8f));
  CHECK(!capture.active()); CHECK(contains(1, ",STOP,PORTABLE,"));
  const size_t previous = fakeFlashFiles[1].length;
  Capture<FlashStore> reboot(store);
  CHECK(reboot.start(0, "RELAY", warming)); CHECK(reboot.id() == 2);
  CHECK(fakeFlashFiles[1].length == previous);  // reboot never appends/overwrites old test
  fakeFlashUsedExtra = LittleFS.totalBytes() - RESERVE_BYTES;
  reboot.poll(PERIOD_MS, good(PERIOD_MS)); CHECK(!reboot.active());
  CHECK(!strcmp(reboot.error(), "STORAGE_FULL")); CHECK(contains(2, ",STORAGE_FULL,RELAY,"));
  resetFlash(); CHECK(store.begin());
  Capture<FlashStore> broken(store); CHECK(broken.start(0, "RELAY", warming));
  fakeFlashWriteFails = true; broken.poll(70, good(70));
  CHECK(!broken.active()); CHECK(!strcmp(broken.error(), "WRITE_FAILED"));
  resetFlash(); CHECK(store.begin());
  for (unsigned id = 1; id <= MAX_FILES; ++id) fakeFlashFiles[id].exists = true;
  Capture<FlashStore> full(store); CHECK(!full.start(0, "RELAY", warming));
  CHECK(!strcmp(full.error(), "FILE_LIMIT"));
  Serial.clear(); FlashLogger noSlots; noSlots.begin(0, "RELAY", Sample{});
  CHECK(!noSlots.active()); CHECK(strstr(Serial.output, "BAT_LOG_ERROR,FILE_LIMIT"));
  resetFlash(); CHECK(store.begin());
  Capture<FlashStore> slowStartup(store); CHECK(slowStartup.start(0, "RELAY", warming));
  slowStartup.poll(5001, warming); CHECK(contains(1, ",GAP,RELAY,WARMING_UP,,,,UNKNOWN,0.0000,0.0000,1"));
  slowStartup.poll(10000, warming); CHECK(!contains(1, "0.0000,0.0000,2"));
  resetFlash(); CHECK(store.begin());
  Capture<FlashStore> stalledStartup(store); CHECK(stalledStartup.start(0, "RELAY", warming));
  stalledStartup.poll(10000, good(10000));
  CHECK(contains(1, "10000,10000,GAP,RELAY,OK,4.000,100.00,90,VOLTAGE_ESTIMATE,0.0000,0.0000,1"));
  resetFlash(); CHECK(store.begin());
  Capture<FlashStore> wrap(store); CHECK(wrap.start(UINT32_MAX - 1000, "RELAY", warming));
  wrap.poll(50, good(50)); CHECK(contains(1, "50,1051,DATA,"));
  const char *input = "123456789";
  CHECK((crcUpdate(0xffffffffUL, reinterpret_cast<const uint8_t *>(input), 9) ^ 0xffffffffUL) == 0xcbf43926UL);
  CHECK(parseId("64") == 64); CHECK(parseId("001") == 1);
  CHECK(!parseId("65") && !parseId("0") && !parseId("1 x") && !parseId("0001"));
}
void commandTests() {
  resetFlash(); fakeFlashValid = false; fakeFlashMounted = false;
  const unsigned formats = fakeFlashFormatCount;
  FlashLogger setup; setup.begin(0, "PORTABLE", Sample{});
  CHECK(!setup.active()); CHECK(fakeFlashFormatCount == formats);  // nonempty failed mount: preserve
  fakePartitionErased = true;
  FlashLogger firstBoot; firstBoot.begin(0, "PORTABLE", Sample{});
  CHECK(firstBoot.active()); CHECK(firstBoot.id() == 1); CHECK(fakeFlashFormatCount == formats + 1);
  firstBoot.poll(70, good(70));
  const size_t saved = fakeFlashFiles[1].length;
  const uint32_t savedCrc = crcUpdate(0xffffffffUL, fakeFlashFiles[1].data, saved);
  // Power off/on (including USB) must automatically create a DIFFERENT file.
  FlashLogger batteryBoot; Serial.clear(); batteryBoot.begin(0, "PORTABLE", Sample{});
  CHECK(batteryBoot.active()); CHECK(batteryBoot.id() == 2);
  CHECK(fakeFlashFiles[1].length == saved);
  CHECK(crcUpdate(0xffffffffUL, fakeFlashFiles[1].data, saved) == savedCrc);
  Serial.clear(); batteryBoot.command("LOG READ 1", 1, good(1));
  CHECK(strstr(Serial.output, "BAT_LOG_ERROR,BUSY"));
  Serial.clear(); batteryBoot.command("LOG FORMAT ERASE", 2, good(2));
  CHECK(strstr(Serial.output, "BAT_LOG_ERROR,BUSY")); CHECK(fakeFlashFormatCount == formats + 1);
  batteryBoot.command("LOG STOP", 3, good(3)); CHECK(!batteryBoot.active());
  FlashLogger usbBoot; usbBoot.begin(0, "PORTABLE", Sample{}); CHECK(usbBoot.active()); CHECK(usbBoot.id() == 3);
  usbBoot.poll(70, good(70)); CHECK(fakeFlashFiles[1].length == saved);
  usbBoot.command("LOG STOP", 100, good(100)); CHECK(!usbBoot.active());
  usbBoot.poll(30000, good(30000)); CHECK(!usbBoot.active());  // STOP holds until reboot
  Serial.clear(); usbBoot.command("LOG LIST", 0, Sample{});
  CHECK(strstr(Serial.output, "BAT_LOG_FILE,1,")); CHECK(strstr(Serial.output, "BAT_LOG_LIST_END"));
  Serial.clear(); usbBoot.command("LOG READ 1", 0, Sample{});
  for (unsigned i = 0; i < 100 && usbBoot.busy(); ++i) usbBoot.poll(i, Sample{});
  CHECK(!usbBoot.busy()); CHECK(strstr(Serial.output, "BAT_LOG_BEGIN,1,"));
  CHECK(strstr(Serial.output, "BAT_LOG_CHUNK,1,0,")); CHECK(strstr(Serial.output, "BAT_LOG_END,1,"));
  CHECK(fakeFlashFiles[1].length == saved);
  Serial.clear(); usbBoot.command("LOG READ ../../1", 0, Sample{});
  CHECK(strstr(Serial.output, "BAT_LOG_ERROR,BAD_ID"));
  Serial.clear(); usbBoot.command("LOG READ 1", 0, Sample{}); fakeFlashReadFails = true;
  usbBoot.poll(1, Sample{}); CHECK(strstr(Serial.output, "BAT_LOG_ERROR,READ_FAILED"));
  CHECK(!usbBoot.busy()); fakeFlashReadFails = false;
  Serial.clear(); usbBoot.command("LOG DELETE 1", 0, Sample{});
  CHECK(!fakeFlashFiles[1].exists); CHECK(strstr(Serial.output, "BAT_LOG_DELETED"));
  Serial.clear(); usbBoot.command("LOG ARM", 0, Sample{});
  CHECK(strstr(Serial.output, "BAT_LOG_AUTO_START")); CHECK(!usbBoot.active());
  resetFlash(); fakeFlashValid = false; fakeFlashMounted = false; fakePartitionErased = true;
  fakePartitionReadFailure = true; const unsigned beforeReadFailure = fakeFlashFormatCount;
  FlashLogger readFailure; readFailure.begin(0, "RELAY", Sample{});
  CHECK(!readFailure.active()); CHECK(fakeFlashFormatCount == beforeReadFailure);
  fakePartitionReadFailure = false; fakePartitionMissing = true;
  FlashLogger missing; missing.begin(0, "RELAY", Sample{});
  CHECK(!missing.active()); CHECK(fakeFlashFormatCount == beforeReadFailure);
  resetFlash(); fakeFlashFiles[1].exists = true; fakeFlashFiles[1].length = 1; fakeFlashFiles[1].data[0] = 42;
  fakeFlashValid = false; fakeFlashMounted = false;
  const unsigned beforeCorruption = fakeFlashFormatCount;
  FlashLogger corrupt; corrupt.begin(0, "RELAY", Sample{});
  CHECK(!corrupt.active()); CHECK(fakeFlashFormatCount == beforeCorruption);
  CHECK(fakeFlashFiles[1].exists && fakeFlashFiles[1].data[0] == 42);
}
int main(int argc, char **argv) {
  if (argc == 2 && !strcmp(argv[1], "--export")) {
    resetFlash();
    FlashLogger logger; logger.begin(0, "PORTABLE", Sample{});
    for (uint32_t at = 100; at <= PERIOD_MS; at += 100) logger.poll(at, good(at, at / 36000.0f));
    logger.command("LOG STOP", PERIOD_MS + 100, good(PERIOD_MS + 100, 1));
    Serial.clear(); logger.command("LOG READ 1", 0, Sample{});
    for (unsigned i = 0; i < 100 && logger.busy(); ++i) logger.poll(i, Sample{});
    printf("%s", Serial.output); return 0;
  }
  captureTests(); commandTests();
  printf("PASS %d assertions; auto-start per boot/retained sessions/blank-only init/USB retrieval/faults (fake filesystem)\n", assertions);
}
