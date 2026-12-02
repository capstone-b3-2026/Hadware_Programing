#include <stdlib.h>
#if defined(TEST_TRACKER_APP)
#include "../../src/pendaki_real_ina219.cpp"
#else
#include "../../src/relay_real_ina219.cpp"
#endif
static int assertions = 0;
#define CHECK(c) do { ++assertions; if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); exit(1); } } while (0)
int main() {
  LittleFS.format();
  setup(); CHECK(batteryMonitor.logActive()); CHECK(batteryMonitor.logId() == 1);
  CHECK(fakeBootCounter == 1);
  Wire.busMv = 4000; Wire.shuntRaw = 1000;  // real driver: +10mV/0.1ohm = 100mA
  for (fakeMillis = 0; fakeMillis <= 60200; fakeMillis += 10) loop();
  CHECK(radio.txCount > 0);
  CHECK(batteryMonitor.estimate.dischargedMah > 1.6f);
  CHECK(batteryMonitor.estimate.dischargedMah < 1.8f);
  CHECK(fakeFlashFiles[1].length > 250);
  Serial.clear(); Serial.feed("BAT RESET\n"); loop();
  CHECK(strstr(Serial.output, "BAT_LOG_ERROR,ACTIVE"));
  CHECK(batteryMonitor.estimate.dischargedMah > 1.6f);
  Serial.clear(); Serial.feed("LOG STOP\n"); loop();
  CHECK(!batteryMonitor.logActive()); CHECK(strstr(Serial.output, "BAT_LOG_STOPPED,1,OK"));
  const size_t length = fakeFlashFiles[1].length;
  Serial.clear(); Serial.feed("LOG READ 1\n");
  for (unsigned i = 0; i < 100; ++i) { fakeMillis += 10; loop(); }
  CHECK(strstr(Serial.output, "BAT_LOG_END,1,")); CHECK(fakeFlashFiles[1].length == length);
  CHECK(sizeof(Packet) == 81);  // logging is separate from the wire protocol
  printf("PASS %d assertions; actual INA219 app + flash recording + USB commands + radio (fake peripherals)\n", assertions);
}
