#pragma once
#include <Arduino.h>
#include <LoRa_E220.h>
#include <Preferences.h>
#include "config.h"
#include "real_config.h"
#include "real_logic.h"

namespace RealFirmware {
using namespace RealProtocol;

class Radio {
 public:
  HardwareSerial uart{1};
  LoRa_E220 modem{LORA_RX_PIN, LORA_TX_PIN, &uart, LORA_AUX_PIN,
                 LORA_M0_PIN, LORA_M1_PIN, LORA_UART_BAUD_RATE};
  Decoder decoder;
  uint32_t txCount = 0, txErrors = 0, auxStalls = 0;
  bool ready = false;
  bool begin() {
    uart.setRxBufferSize(2048);
    uart.setTxBufferSize(512);
    if (!modem.begin()) return false;
    auto result = modem.getConfiguration();
    if (result.status.code != E220_SUCCESS || !result.data) { result.close(); return false; }
    Configuration c = *reinterpret_cast<Configuration *>(result.data);
    result.close();
    c.ADDH = LORA_ADDRESS_HIGH; c.ADDL = LORA_ADDRESS_LOW; c.CHAN = LORA_CHANNEL;
    c.SPED.uartBaudRate = UART_BPS_9600; c.SPED.uartParity = MODE_00_8N1;
    c.SPED.airDataRate = AIR_DATA_RATE_010_24;
    c.OPTION.subPacketSetting = SPS_200_00;
    c.OPTION.RSSIAmbientNoise = RSSI_AMBIENT_NOISE_DISABLED;
    c.OPTION.transmissionPower = REAL_TX_POWER_DBM == 22 ? POWER_22 :
        REAL_TX_POWER_DBM == 17 ? POWER_17 : REAL_TX_POWER_DBM == 13 ? POWER_13 : POWER_10;
    c.TRANSMISSION_MODE.fixedTransmission = FT_TRANSPARENT_TRANSMISSION;
    c.TRANSMISSION_MODE.enableRSSI = RSSI_ENABLED;
    c.TRANSMISSION_MODE.enableLBT = LORA_ENABLE_LBT ? LBT_ENABLED : LBT_DISABLED;
    c.TRANSMISSION_MODE.WORPeriod = WOR_2000_011;
    // RAM configuration each boot; no unnecessary EEPROM write on every reset.
    if (modem.setConfiguration(c, WRITE_CFG_PWR_DWN_LOSE).code != E220_SUCCESS) return false;
    auto check = modem.getConfiguration();
    bool ok = check.status.code == E220_SUCCESS && check.data;
    if (ok) {
      const auto &actual = *reinterpret_cast<Configuration *>(check.data);
      ok = actual.ADDH == c.ADDH && actual.ADDL == c.ADDL && actual.CHAN == c.CHAN &&
           actual.SPED.uartBaudRate == c.SPED.uartBaudRate &&
           actual.SPED.uartParity == c.SPED.uartParity &&
           actual.SPED.airDataRate == c.SPED.airDataRate &&
           actual.OPTION.subPacketSetting == c.OPTION.subPacketSetting &&
           actual.OPTION.transmissionPower == c.OPTION.transmissionPower &&
           actual.TRANSMISSION_MODE.enableRSSI == c.TRANSMISSION_MODE.enableRSSI &&
           actual.TRANSMISSION_MODE.enableLBT == c.TRANSMISSION_MODE.enableLBT &&
           actual.TRANSMISSION_MODE.fixedTransmission == c.TRANSMISSION_MODE.fixedTransmission;
    }
    check.close();
    modem.setMode(MODE_0_NORMAL);
    ready = ok;
    if (ok) Serial.printf("REAL_V2 radio ready; channel=%u UART=9600 air=2.4kbps power=%ddBm RSSI=on LBT=%u\n",
                          LORA_CHANNEL, REAL_TX_POWER_DBM, LORA_ENABLE_LBT);
    // Do not use getChannelDescription(): its compile-time band defaults to 410.
    return ok;
  }
  void poll(uint32_t now) {
    int budget = 256;
    while (budget-- && uart.available()) {
      decoder.push(static_cast<uint8_t>(uart.read())); lastRx_ = now;
    }
    if (decoder.buffered() && now - lastRx_ > REAL_RX_PARTIAL_TIMEOUT_MS)
      decoder.expirePartial();
    if (digitalRead(LORA_AUX_PIN) == LOW) {
      highSince_ = now;
      if (now - lastAuxHigh_ > 10000 && !stallReported_) {
        ++auxStalls; stallReported_ = true;
        Serial.println("RADIO_FAULT AUX low >10s; RX retained, check power/wiring");
      }
    } else { lastAuxHigh_ = now; stallReported_ = false; }
  }
  bool canSend(uint32_t now) {
    return ready && digitalRead(LORA_AUX_PIN) == HIGH &&
           now - highSince_ >= REAL_AUX_STABLE_MS &&
           now - lastTx_ >= REAL_TX_GAP_MS && now - lastRx_ >= REAL_AUX_STABLE_MS &&
           decoder.buffered() == 0 && uart.available() == 0 &&
           uart.availableForWrite() >= static_cast<int>(sizeof(Packet));
  }
  bool send(Packet p, uint32_t now) {
    if (!canSend(now)) return false;
    seal(p);
    // Intentionally NOT modem.sendMessage(): that calls cleanUARTBuffer() after
    // TX and discards incoming traffic. UART TX is buffered; no blocking AUX wait.
    const size_t n = uart.write(reinterpret_cast<const uint8_t *>(&p), sizeof(p));
    lastTx_ = now; highSince_ = now;
    if (n != sizeof(p)) { ++txErrors; return false; }
    ++txCount; return true;  // UART queued, NOT a claim of over-air delivery
  }
 private:
  uint32_t highSince_ = 0, lastTx_ = 0, lastRx_ = 0, lastAuxHigh_ = 0;
  bool stallReported_ = false;
};

inline uint32_t nextBootId(const char *storageNamespace = "real_tracker") {
  Preferences storage;
  if (!storage.begin(storageNamespace, false)) return 0;
  const uint32_t previous = storage.getUInt("boot", 0);
  uint32_t next = previous == UINT32_MAX ? 0 : previous + 1;
  if (next && storage.putUInt("boot", next) != sizeof(next)) next = 0;
  storage.end();
  return next;  // fail closed if persistence fails: never fabricate a reboot ID
}
inline uint32_t jitter(uint32_t low, uint32_t high) {
  return low + static_cast<uint32_t>(random(static_cast<long>(high - low + 1)));
}
inline void nodeLabel(uint16_t id, char *buffer, size_t capacity) {
  if (id <= 26) snprintf(buffer, capacity, "Pendaki %c", 'A' + id - 1);
  else snprintf(buffer, capacity, "Node %u", id);
}
inline void routeLabel(const Packet &p, char *buffer, size_t capacity) {
  if (!p.routeLength) { snprintf(buffer, capacity, "LANGSUNG"); return; }
  size_t used = 0;
  for (uint8_t i = 0; i < p.routeLength; ++i) {
    int n = snprintf(buffer + used, capacity - used, "%sR%u", i ? ">" : "", p.route[i]);
    if (n < 0 || static_cast<size_t>(n) >= capacity - used) break;
    used += n;
  }
}
inline void radioStats(const Radio &r, uint32_t queueOverflows = 0) {
  Serial.printf("CSV_RADIO,%lu,%lu,%lu,%lu,%lu,%lu,%lu\n",
      static_cast<unsigned long>(r.txCount), static_cast<unsigned long>(r.txErrors),
      static_cast<unsigned long>(r.decoder.badFrames), static_cast<unsigned long>(r.decoder.discardedBytes),
      static_cast<unsigned long>(r.decoder.overflows), static_cast<unsigned long>(r.auxStalls),
      static_cast<unsigned long>(queueOverflows));
}
}  // namespace RealFirmware
