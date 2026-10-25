#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
static int fakeAux = 1;
constexpr int LOW = 0, HIGH = 1;
constexpr int UART_BPS_RATE_9600 = 9600;
inline int digitalRead(int) { return fakeAux; }
inline long random(long) { return 0; }
struct FakeConsole {
  template<class... Args> int printf(const char *, Args...) { return 0; }
  void println(const char * = "") {}
};
static FakeConsole Serial;
class HardwareSerial {
 public:
  explicit HardwareSerial(int) {}
  size_t setRxBufferSize(size_t n) { return n; }
  size_t setTxBufferSize(size_t n) { return n; }
  int availableForWrite() { return 512; }
  int available() { return static_cast<int>(rxEnd - rxAt); }
  int read() { return rxAt < rxEnd ? rx[rxAt++] : -1; }
  size_t write(const uint8_t *p, size_t n) {
    memcpy(tx, p, n); txSize = n;
    if (inject) for (size_t i = 0; i < injectSize; ++i) rx[rxEnd++] = inject[i];
    return n;
  }
  uint8_t rx[2048]{}, tx[2048]{};
  size_t rxAt = 0, rxEnd = 0, txSize = 0;
  const uint8_t *inject = nullptr;
  size_t injectSize = 0;
};
