#include <stdlib.h>
#include "real_radio.h"
using namespace RealProtocol;
using namespace RealFirmware;
int assertions = 0;
#define CHECK(condition) do { ++assertions; if (!(condition)) { \
  fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition); exit(1); } } while (0)
int main() {
  Radio radio; CHECK(radio.begin()); CHECK(radio.ready);
  CHECK(!radio.canSend(10)); CHECK(radio.canSend(1000));
  auto packet = makePacket(Type::Gps, 1, 1); packet.sequence = 123; seal(packet);
  uint8_t receive[sizeof(Packet) + 1]; memcpy(receive, &packet, sizeof(Packet));
  receive[sizeof(Packet)] = 166;
  radio.uart.inject = receive; radio.uart.injectSize = sizeof(receive);
  CHECK(radio.send(packet, 1000));
  CHECK(radio.uart.available() == sizeof(receive));  // RX arriving DURING TX not erased
  CHECK(radio.txCount == 1); CHECK(radio.uart.txSize == sizeof(Packet));
  CHECK(!radio.canSend(1001));
  radio.poll(1100);
  Packet out; int16_t rssi;
  CHECK(radio.decoder.pop(out, rssi)); CHECK(out.sequence == 123); CHECK(rssi == -90);
  CHECK(radio.canSend(1500));
  fakeAux = LOW; radio.poll(1600); CHECK(!radio.canSend(1700));
  fakeAux = HIGH; radio.poll(1700); CHECK(radio.canSend(1700));
  fakeAux = LOW; radio.poll(1800); fakeAux = HIGH;
  CHECK(!radio.canSend(1801)); CHECK(radio.canSend(1820));
  radio.uart.rx[radio.uart.rxEnd++] = 0x4c;
  radio.poll(2000); CHECK(!radio.canSend(2300));
  radio.poll(2700); CHECK(radio.decoder.buffered() == 0); CHECK(radio.canSend(2700));
  fakeAux = LOW; radio.poll(15000); CHECK(radio.auxStalls == 1);
  radio.poll(16000); CHECK(radio.auxStalls == 1); fakeAux = HIGH;
  Radio failed; fakeModemFailure = true; CHECK(!failed.begin()); CHECK(!failed.ready);
  fakeModemFailure = false; fakeReadbackFailure = true; CHECK(!failed.begin());
  fakeReadbackFailure = false;
  CHECK(nextBootId() == 1); CHECK(nextBootId() == 2);
  fakeStorageFailure = true; CHECK(nextBootId() == 0); fakeStorageFailure = false;
  fakeBootCounter = UINT32_MAX; CHECK(nextBootId() == 0);
  printf("PASS %d assertions; radio UART/AUX/RX retention/config readback/NVS (fake hardware)\n", assertions);
}
