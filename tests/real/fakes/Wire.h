#pragma once
#include "Arduino.h"
class TwoWire {
 public:
  bool present = true, ioFailure = false, shortRead = false, ready = true;
  bool wrongConfig = false, overflow = false;
  int sda = -1, scl = -1, timeout = 0;
  uint16_t config = 0, busMv = 3800;
  int16_t shuntRaw = 1000;
  unsigned triggers = 0;
  void begin(int a, int b) { sda = a; scl = b; }
  void setTimeOut(int ms) { timeout = ms; }
  void beginTransmission(uint8_t) { n_ = 0; }
  size_t write(uint8_t c) { tx_[n_++] = c; return 1; }
  uint8_t endTransmission(bool = true) {
    if (!present || ioFailure) return 2;
    if (n_ >= 1) reg_ = tx_[0];
    if (n_ == 3 && reg_ == 0) { config = (tx_[1] << 8) | tx_[2]; ++triggers; }
    return 0;
  }
  uint8_t requestFrom(uint8_t, uint8_t) {
    if (!present || ioFailure || shortRead) return 0;
    uint16_t value = reg_ == 0 ? static_cast<uint16_t>(config ^ (wrongConfig ? 1 : 0)) :
        reg_ == 1 ? static_cast<uint16_t>(shuntRaw) :
        static_cast<uint16_t>((busMv / 4 << 3) | (ready ? 2 : 0) | (overflow ? 1 : 0));
    rx_[0] = value >> 8; rx_[1] = value; at_ = 0; return 2;
  }
  int read() { return at_ < 2 ? rx_[at_++] : -1; }
 private:
  uint8_t tx_[4]{}, rx_[2]{}, n_ = 0, at_ = 0, reg_ = 0;
};
static TwoWire Wire;
