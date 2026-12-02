#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
static int fakeAux = 1;
static uint32_t fakeMillis = 0;
constexpr int LOW = 0, HIGH = 1;
static int fakeInputPin = -1, fakeInputLevel = HIGH;
constexpr int OUTPUT = 1, INPUT = 0, INPUT_PULLUP = 2, SERIAL_8N1 = 0;
inline void pinMode(int, int) {}
inline void digitalWrite(int, int) {}
constexpr int UART_BPS_RATE_9600 = 9600;
inline int digitalRead(int pin) { return pin == fakeInputPin ? fakeInputLevel : fakeAux; }
inline long random(long) { return 0; }
inline uint32_t millis() { return fakeMillis; }
inline void delay(uint32_t ms) { fakeMillis += ms; }
inline void randomSeed(uint32_t) {}
struct FakeConsole {
  char output[8192]{};
  size_t used = 0;
  char input[256]{};
  size_t inputAt = 0, inputEnd = 0;
  int available() { return static_cast<int>(inputEnd - inputAt); }
  int read() { return inputAt < inputEnd ? input[inputAt++] : -1; }
  void feed(const char *s) { inputAt = 0; inputEnd = strlen(s); memcpy(input, s, inputEnd); }
  void begin(unsigned long) {}
  size_t setTxBufferSize(size_t n) { return n; }
  int availableForWrite() { return 512; }
  size_t write(const uint8_t *bytes, size_t length) {
    const size_t available = sizeof(output) - used - 1;
    if (length > available) length = available;
    memcpy(output + used, bytes, length); used += length; output[used] = 0;
    return length;
  }
  void clear() { used = 0; output[0] = 0; }
  void print(const char *text) {
    size_t n = strlen(text);
    if (n >= sizeof(output) - used) n = sizeof(output) - used - 1;
    memcpy(output + used, text, n); used += n; output[used] = 0;
  }
  void print(char c) { char text[2] = {c, 0}; print(text); }
  void print(int n) { char text[16]; snprintf(text, sizeof(text), "%d", n); print(text); }
  template<class... Args> int printf(const char *fmt, Args... args) {
    char text[512]; int n = snprintf(text, sizeof(text), fmt, args...); print(text); return n;
  }
  void println(const char *text = "") { print(text); print("\n"); }
};
static FakeConsole Serial;
class HardwareSerial {
 public:
  explicit HardwareSerial(int) {}
  void begin(unsigned long, int, int, int) {}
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
