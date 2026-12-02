#include <math.h>
#include <stdlib.h>
#include "../../src/relay_real_ina219.cpp"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); return 1; } } while (0)

int main() {
  RelayPowerTest::Energy energy;
  energy.sample(UINT32_MAX - 99, 4000, 100);
  energy.sample(0, 4000, -100);  // 100 ms across rollover, including zero crossing
  CHECK(energy.coveredMs == 100);
  CHECK(fabs(energy.outWh - 10000.0 / 3.6e9) < 1e-12);
  CHECK(fabs(energy.inWh - energy.outWh) < 1e-12);
  energy.invalidate();
  energy.sample(200, 4000, 100);
  energy.sample(800, 4000, 100);  // long gap also excludes energy
  CHECK(energy.breaks == 2 && energy.coveredMs == 100);

  LittleFS.format();
  Wire.dual = true;
  // Forward exercises operation without the optional sensor; solar uses both.
  Wire.secondPresent = RelayPowerTest::MODE == RelayPowerTest::Solar;
  Wire.busMv = 4000;
  setup();
  CHECK(batteryMonitor.logActive() && batteryMonitor.logId() == 1);
  for (fakeMillis = 0; fakeMillis <= 300; fakeMillis += 5) loop();
  CHECK(radio.ready);
  auto gps = makePacket(Type::Gps, 1, 42);
  gps.sequence = 7;
  seal(gps);
  CHECK(valid(gps));
  memcpy(radio.uart.rx, &gps, sizeof(gps));
  radio.uart.rx[sizeof(gps)] = 220;
  radio.uart.rxEnd = sizeof(gps) + 1;
  for (; fakeMillis <= 5100; fakeMillis += 5) {
    fakeAux = fakeMillis >= 2600 && fakeMillis <= 2640 ? LOW : HIGH;
    loop();
  }
  const auto &m = batteryMonitor.power;
  CHECK(m.rxGps == 1 && m.battery.samples > 45);
  CHECK(m.auxLowMs > 0 && m.auxTransitions == 2);
  CHECK(fabs(m.battery.outWh * 3.6e9 / m.battery.coveredMs - 401.0) < 0.01);
  if (RelayPowerTest::MODE == RelayPowerTest::Rx) {
    CHECK(!m.forwardedGps && !m.ownTx && !radio.txCount);
  } else {
    CHECK(m.forwardedGps == 1 && m.ownTx == 1 && radio.txCount == 2);
    CHECK(m.gpsWaitMs >= RELAY_FORWARD_DELAY_MS);
  }
  if (RelayPowerTest::MODE == RelayPowerTest::Forward) {
    CHECK(strstr(Serial.output, "CSV_RELAY_POWER_PACKET,RX_DECODED,"));
    CHECK(strstr(Serial.output, "CSV_RELAY_POWER_PACKET,TX_UART_QUEUED,"));
    CHECK(m.loadState == GaugeState::NoDevice && !m.load.samples);
  }
  if (RelayPowerTest::MODE == RelayPowerTest::Solar) {
    CHECK(m.loadState == GaugeState::Ok && m.load.samples > 45);
    CHECK(fabs(m.load.outWh * 3.6e9 / m.load.coveredMs - 250.25) < 0.01);
  }
  CHECK(sizeof(Packet) == 81);
  Serial.feed("LOG STOP\n"); loop();
  CHECK(!batteryMonitor.logActive() && strstr(Serial.output, "BAT_LOG_STOPPED,1,OK"));
  // Emit real persisted bytes so the Python report can check column alignment.
  const auto &file = fakeFlashFiles[1];
  CHECK(fwrite(file.data, 1, file.length, stdout) == file.length);
}
