#pragma once
#include "Arduino.h"
enum {
  E220_SUCCESS, UART_BPS_9600, MODE_00_8N1, AIR_DATA_RATE_010_24,
  SPS_200_00, RSSI_AMBIENT_NOISE_DISABLED, POWER_22, POWER_17, POWER_13,
  POWER_10, FT_TRANSPARENT_TRANSMISSION, RSSI_ENABLED, LBT_ENABLED,
  LBT_DISABLED, WOR_2000_011, WRITE_CFG_PWR_DWN_LOSE, MODE_0_NORMAL
};
struct Configuration {
  int ADDH = 0, ADDL = 0, CHAN = 0;
  struct { int uartBaudRate = 0, uartParity = 0, airDataRate = 0; } SPED;
  struct { int subPacketSetting = 0, RSSIAmbientNoise = 0, transmissionPower = 0; } OPTION;
  struct { int fixedTransmission = 0, enableRSSI = 0, enableLBT = 0, WORPeriod = 0; } TRANSMISSION_MODE;
};
struct ResponseStatus { int code = E220_SUCCESS; };
struct ResponseStructContainer {
  ResponseStatus status;
  void *data = nullptr;
  void close() {}
};
static Configuration fakeConfig;
static bool fakeModemFailure = false, fakeReadbackFailure = false;
class LoRa_E220 {
 public:
  LoRa_E220(int, int, HardwareSerial *, int, int, int, int) {}
  bool begin() { return !fakeModemFailure; }
  ResponseStructContainer getConfiguration() {
    if (fakeReadbackFailure) fakeConfig.CHAN = 255;
    ResponseStructContainer r; r.data = &fakeConfig; return r;
  }
  ResponseStatus setConfiguration(Configuration c, int) { fakeConfig = c; return ResponseStatus{}; }
  void setMode(int) {}
};
