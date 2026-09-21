#include <Arduino.h>
#include <LoRa_E220.h>
#include <math.h>
#include <string.h>

#include "config.h"
#include "protocol.h"

#if defined(NODE_ROLE_TRACKER)
#include <TinyGPSPlus.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#endif

#ifndef LED_BUILTIN
#define LED_BUILTIN 2
#endif

namespace {

using namespace RadioProtocol;

constexpr size_t RECEIVE_BUFFER_SIZE = 160;
bool loraReady = false;

// Modul LoRa EBYTE E220-900T22D bicara lewat UART (bukan SPI). Dipetakan ke
// UART1 ESP32 lewat GPIO matrix sehingga bisa memakai pin bebas di config.h.
HardwareSerial loraSerial(1);
// Perhatian: konstruktor library ini menamai parameter pertama "txE220pin" tapi
// artinya pin ESP32 yang tersambung ke jalur TX E220 (jadi pin RX di sisi ESP32),
// dan parameter kedua "rxE220pin" adalah pin ESP32 yang tersambung ke jalur RX
// E220 (pin TX di sisi ESP32). Urutan sebenarnya: (pin RX ESP32, pin TX ESP32, ...).
LoRa_E220 e220(LORA_RX_PIN, LORA_TX_PIN, &loraSerial, LORA_AUX_PIN, LORA_M0_PIN,
               LORA_M1_PIN, LORA_UART_BAUD_RATE);

void formatNodeLabel(uint16_t nodeId, char *buffer, size_t bufferSize) {
  if (nodeId >= 1 && nodeId <= 26) {
    snprintf(buffer, bufferSize, "Pendaki %c", 'A' + nodeId - 1);
  } else {
    snprintf(buffer, bufferSize, "Node %u", nodeId);
  }
}

void formatRoute(const uint16_t *route, uint8_t routeLength,
                 char *buffer, size_t bufferSize) {
  if (routeLength == 0) {
    snprintf(buffer, bufferSize, "LANGSUNG");
    return;
  }

  size_t used = 0;
  buffer[0] = '\0';
  for (uint8_t i = 0; i < routeLength && i < MAX_RELAY_HOPS; ++i) {
    const int written = snprintf(buffer + used, bufferSize - used,
                                 "%sR%u", i == 0 ? "" : ">", route[i]);
    if (written < 0 || static_cast<size_t>(written) >= bufferSize - used) {
      buffer[bufferSize - 1] = '\0';
      return;
    }
    used += static_cast<size_t>(written);
  }
}

bool routeContains(const uint16_t *route, uint8_t routeLength, uint16_t id) {
  for (uint8_t i = 0; i < routeLength && i < MAX_RELAY_HOPS; ++i) {
    if (route[i] == id) {
      return true;
    }
  }
  return false;
}

bool initializeLoRa() {
  Serial.println("Mencoba menghubungkan modul LoRa E220...");
  if (!e220.begin()) {
    Serial.println(
        "GAGAL: modul LoRa tidak merespons. Periksa kabel VCC/GND/TXD/RXD/M0/M1/AUX.");
    return false;
  }

  ResponseStructContainer configResult = e220.getConfiguration();
  if (configResult.status.code != E220_SUCCESS) {
    Serial.printf("GAGAL membaca konfigurasi LoRa: %s\n",
                  configResult.status.getResponseDescription().c_str());
    configResult.close();
    return false;
  }

  Configuration configuration = *reinterpret_cast<Configuration *>(configResult.data);
  configResult.close();

  configuration.ADDH = LORA_ADDRESS_HIGH;
  configuration.ADDL = LORA_ADDRESS_LOW;
  configuration.CHAN = LORA_CHANNEL;
  configuration.SPED.uartBaudRate = UART_BPS_9600;
  configuration.SPED.uartParity = MODE_00_8N1;
  configuration.SPED.airDataRate = AIR_DATA_RATE_010_24;
  configuration.OPTION.subPacketSetting = SPS_200_00;
  configuration.OPTION.RSSIAmbientNoise = RSSI_AMBIENT_NOISE_DISABLED;
  configuration.OPTION.transmissionPower = LORA_TX_POWER;
  configuration.TRANSMISSION_MODE.fixedTransmission = FT_TRANSPARENT_TRANSMISSION;
  configuration.TRANSMISSION_MODE.enableRSSI = RSSI_ENABLED;
  configuration.TRANSMISSION_MODE.enableLBT = LBT_DISABLED;
  configuration.TRANSMISSION_MODE.WORPeriod = WOR_2000_011;

  ResponseStatus setResult =
      e220.setConfiguration(configuration, WRITE_CFG_PWR_DWN_SAVE);
  if (setResult.code != E220_SUCCESS) {
    Serial.printf("GAGAL menulis konfigurasi LoRa: %s\n",
                  setResult.getResponseDescription().c_str());
    return false;
  }

  e220.setMode(MODE_0_NORMAL);

  Serial.printf("LoRa siap: %s, baud UART %lu\n",
                configuration.getChannelDescription().c_str(),
                static_cast<unsigned long>(LORA_UART_BAUD_RATE));
  return true;
}

bool sendBinaryPacket(const void *packet, size_t packetSize) {
  const ResponseStatus result = e220.sendMessage(packet, static_cast<uint8_t>(packetSize));
  return result.code == E220_SUCCESS;
}

// Modul E220 menambahkan satu byte RSSI mentah di akhir setiap paket yang
// diterima (TRANSMISSION_MODE.enableRSSI diaktifkan di initializeLoRa()).
// dBm = byte - 256, sesuai konvensi modul EBYTE.
bool receiveBinaryPacket(uint8_t *buffer, size_t capacity, size_t &receivedSize,
                         int &rssi) {
  if (loraSerial.available() <= 0) {
    return false;
  }
  delay(LORA_RECEIVE_SETTLE_MS);

  receivedSize = 0;
  while (loraSerial.available() && receivedSize < capacity) {
    buffer[receivedSize++] = static_cast<uint8_t>(loraSerial.read());
  }
  if (receivedSize == 0) {
    return false;
  }

  const uint8_t rssiByte = buffer[receivedSize - 1];
  rssi = static_cast<int>(rssiByte) - 256;
  receivedSize -= 1;
  return true;
}

bool readAndValidateHeader(const uint8_t *buffer, size_t size,
                           PacketHeader &header) {
  if (size < sizeof(PacketHeader)) {
    return false;
  }
  memcpy(&header, buffer, sizeof(header));
  return validHeader(header, size);
}

#if defined(NODE_ROLE_TRACKER)

TinyGPSPlus gps;
HardwareSerial gpsSerial(2);
uint32_t nextSequence = 1;
uint32_t lastSendTime = 0;

Adafruit_SSD1306 display(OLED_SCREEN_WIDTH, OLED_SCREEN_HEIGHT, &Wire, -1);
bool displayReady = false;

void feedGpsParser() {
  while (gpsSerial.available()) {
    gps.encode(static_cast<char>(gpsSerial.read()));
  }
}

uint16_t clampToUint16(double value) {
  if (value <= 0.0) {
    return 0;
  }
  if (value >= 65535.0) {
    return 65535;
  }
  return static_cast<uint16_t>(lround(value));
}

DataPacket createDataPacket(uint32_t sequence) {
  DataPacket packet{};
  packet.header = makeHeader<DataPacket>(PacketType::Data);
  packet.nodeId = NODE_ID;
  packet.sequence = sequence;
  packet.routeLength = 0;
  packet.trackerUptimeMs = millis();

  if (gps.location.isValid() && gps.location.age() <= GPS_MAX_FIX_AGE_MS) {
    packet.gpsFlags |= LocationValid;
    packet.latitudeE7 = static_cast<int32_t>(lround(gps.location.lat() * 1.0e7));
    packet.longitudeE7 = static_cast<int32_t>(lround(gps.location.lng() * 1.0e7));
    packet.gpsAgeMs = gps.location.age();
  }
  if (gps.altitude.isValid()) {
    packet.gpsFlags |= AltitudeValid;
    packet.altitudeCm = static_cast<int32_t>(lround(gps.altitude.meters() * 100.0));
  }
  if (gps.speed.isValid()) {
    packet.gpsFlags |= SpeedValid;
    packet.speedCentiKph = clampToUint16(gps.speed.kmph() * 100.0);
  }
  if (gps.date.isValid()) {
    packet.gpsFlags |= DateValid;
    packet.year = gps.date.year();
    packet.month = gps.date.month();
    packet.day = gps.date.day();
  }
  if (gps.time.isValid()) {
    packet.gpsFlags |= TimeValid;
    packet.hour = gps.time.hour();
    packet.minute = gps.time.minute();
    packet.second = gps.time.second();
  }
  if (gps.satellites.isValid()) {
    const uint32_t satellites = gps.satellites.value();
    packet.satellites = static_cast<uint8_t>(satellites > 255U ? 255U : satellites);
  }
  if (gps.hdop.isValid()) {
    const int32_t hdop = gps.hdop.value();
    packet.hdopCenti = static_cast<uint16_t>(
        hdop <= 0 ? 0 : (hdop > 65535 ? 65535 : hdop));
  }
  return packet;
}

void printTrackerPacket(const DataPacket &packet) {
  char nodeLabel[24];
  formatNodeLabel(packet.nodeId, nodeLabel, sizeof(nodeLabel));
  Serial.printf("\n[%s | TX #%lu] ", nodeLabel,
                static_cast<unsigned long>(packet.sequence));
  if (packet.gpsFlags & LocationValid) {
    Serial.printf("Lat %.7f, Lon %.7f, sat %u, HDOP %.2f\n",
                  packet.latitudeE7 / 1.0e7,
                  packet.longitudeE7 / 1.0e7,
                  packet.satellites,
                  packet.hdopCenti / 100.0);
  } else {
    Serial.println("GPS belum mendapatkan posisi valid.");
  }
}

void initializeDisplay() {
  Wire.begin(OLED_SDA_PIN, OLED_SCL_PIN);
  displayReady = display.begin(SSD1306_SWITCHCAPVCC, OLED_I2C_ADDRESS);
  if (!displayReady) {
    Serial.println("Layar OLED tidak terdeteksi; melanjutkan tanpa layar.");
    return;
  }
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.println("Menunggu GPS & LoRa...");
  display.display();
}

void updateTrackerDisplay(const DataPacket &packet, bool ackReceived,
                          uint32_t rttMs, int ackRssi, const char *routeLabel) {
  if (!displayReady) {
    return;
  }
  char nodeLabel[24];
  formatNodeLabel(packet.nodeId, nodeLabel, sizeof(nodeLabel));

  display.clearDisplay();
  display.setCursor(0, 0);
  display.printf("%s TX#%lu\n", nodeLabel, static_cast<unsigned long>(packet.sequence));

  if (packet.gpsFlags & LocationValid) {
    display.printf("%.5f,%.5f\n", packet.latitudeE7 / 1.0e7, packet.longitudeE7 / 1.0e7);
  } else {
    display.println("GPS: belum fix");
  }
  display.printf("Sat:%u HDOP:%.1f\n", packet.satellites, packet.hdopCenti / 100.0);

  if (ackReceived) {
    display.printf("ACK %s\n", routeLabel);
    display.printf("RTT %lums RSSI%d\n", static_cast<unsigned long>(rttMs), ackRssi);
  } else {
    display.println("ACK timeout");
  }

  display.display();
}

void sendTimingReport(uint32_t sequence, uint32_t rttMs,
                      const AckPacket &ack) {
  delay(LORA_TIMING_REPORT_DELAY_MS);
  TimingPacket timing{};
  timing.header = makeHeader<TimingPacket>(PacketType::Timing);
  timing.nodeId = NODE_ID;
  timing.sequence = sequence;
  timing.roundTripTimeMs = rttMs;
  timing.routeLength = ack.routeLength;
  timing.nextRouteIndex = 0;
  memcpy(timing.route, ack.route, sizeof(timing.route));

  if (!sendBinaryPacket(&timing, sizeof(timing))) {
    Serial.println("Gagal mengirim laporan waktu ke base.");
  }
}

void waitForAck(const DataPacket &packet, uint32_t sendStartedAt) {
  uint8_t buffer[RECEIVE_BUFFER_SIZE];
  const uint32_t waitStartedAt = millis();
  const uint32_t sequence = packet.sequence;

  while (millis() - waitStartedAt < LORA_ACK_TIMEOUT_MS) {
    feedGpsParser();
    size_t size = 0;
    int rssi = 0;
    if (!receiveBinaryPacket(buffer, sizeof(buffer), size, rssi)) {
      delay(1);
      continue;
    }

    PacketHeader header{};
    if (!readAndValidateHeader(buffer, size, header) ||
        header.type != PacketType::Ack || size != sizeof(AckPacket)) {
      continue;
    }

    AckPacket ack{};
    memcpy(&ack, buffer, sizeof(ack));
    if (ack.nodeId != NODE_ID || ack.sequence != sequence ||
        ack.routeLength > MAX_RELAY_HOPS) {
      continue;
    }

    const uint32_t rttMs = millis() - sendStartedAt;
    char routeLabel[40];
    formatRoute(ack.route, ack.routeLength, routeLabel, sizeof(routeLabel));
    Serial.printf("ACK diterima melalui %s | RSSI %d dBm\n", routeLabel, rssi);
    Serial.printf("RTT %lu ms, perkiraan satu arah %.1f ms\n",
                  static_cast<unsigned long>(rttMs), rttMs / 2.0);
    updateTrackerDisplay(packet, true, rttMs, rssi, routeLabel);
    sendTimingReport(sequence, rttMs, ack);
    return;
  }

  Serial.printf("ACK #%lu tidak diterima dalam %lu ms.\n",
                static_cast<unsigned long>(sequence),
                static_cast<unsigned long>(LORA_ACK_TIMEOUT_MS));
  updateTrackerDisplay(packet, false, 0, 0, "");
}

void transmitGpsData() {
  const uint32_t sequence = nextSequence++;
  const DataPacket packet = createDataPacket(sequence);
  printTrackerPacket(packet);
  const uint32_t sendStartedAt = millis();
  if (!sendBinaryPacket(&packet, sizeof(packet))) {
    Serial.println("Pengiriman paket data gagal.");
    return;
  }
  digitalWrite(LED_BUILTIN, !digitalRead(LED_BUILTIN));
  waitForAck(packet, sendStartedAt);
}

#elif defined(NODE_ROLE_BASE)

constexpr size_t MAX_TRACKED_NODES = 26;

struct NodeReceptionState {
  bool used;
  uint16_t nodeId;
  bool hasLastSequence;
  uint32_t lastSequence;
  uint32_t lastTrackerUptimeMs;
  uint32_t totalMissingPackets;
};

NodeReceptionState nodeStates[MAX_TRACKED_NODES]{};

NodeReceptionState *findOrCreateNodeState(uint16_t nodeId) {
  NodeReceptionState *freeSlot = nullptr;
  for (NodeReceptionState &state : nodeStates) {
    if (state.used && state.nodeId == nodeId) {
      return &state;
    }
    if (!state.used && freeSlot == nullptr) {
      freeSlot = &state;
    }
  }
  if (freeSlot != nullptr) {
    freeSlot->used = true;
    freeSlot->nodeId = nodeId;
  }
  return freeSlot;
}

void printGpsData(const DataPacket &packet) {
  if ((packet.gpsFlags & DateValid) && (packet.gpsFlags & TimeValid)) {
    Serial.printf("Waktu GPS (UTC) : %04u-%02u-%02u %02u:%02u:%02u\n",
                  packet.year, packet.month, packet.day,
                  packet.hour, packet.minute, packet.second);
  } else {
    Serial.println("Waktu GPS (UTC) : belum valid");
  }
  if (packet.gpsFlags & LocationValid) {
    Serial.printf("Koordinat       : %.7f, %.7f\n",
                  packet.latitudeE7 / 1.0e7,
                  packet.longitudeE7 / 1.0e7);
    Serial.printf("Google Maps     : https://maps.google.com/?q=%.7f,%.7f\n",
                  packet.latitudeE7 / 1.0e7,
                  packet.longitudeE7 / 1.0e7);
    Serial.printf("Umur data GPS   : %lu ms\n",
                  static_cast<unsigned long>(packet.gpsAgeMs));
  } else {
    Serial.println("Koordinat       : GPS belum fix");
  }
  if (packet.gpsFlags & AltitudeValid) {
    Serial.printf("Ketinggian      : %.2f m\n", packet.altitudeCm / 100.0);
  }
  if (packet.gpsFlags & SpeedValid) {
    Serial.printf("Kecepatan       : %.2f km/jam\n", packet.speedCentiKph / 100.0);
  }
  Serial.printf("Satelit / HDOP  : %u / %.2f\n",
                packet.satellites, packet.hdopCenti / 100.0);
}

void emitCsvData(const DataPacket &packet, uint32_t baseReceivedAtMs,
                 int rssi, uint32_t missingSincePrevious,
                 uint32_t totalMissingPackets) {
  char gpsUtc[24] = "-";
  char nodeLabel[24];
  char routeLabel[40];
  formatNodeLabel(packet.nodeId, nodeLabel, sizeof(nodeLabel));
  formatRoute(packet.route, packet.routeLength, routeLabel, sizeof(routeLabel));
  if ((packet.gpsFlags & DateValid) && (packet.gpsFlags & TimeValid)) {
    snprintf(gpsUtc, sizeof(gpsUtc), "%04u-%02u-%02uT%02u:%02u:%02uZ",
             packet.year, packet.month, packet.day,
             packet.hour, packet.minute, packet.second);
  }

  Serial.printf(
      "CSV_DATA,%lu,%u,%s,%s,%u,%lu,%lu,%u,%s,%.7f,%.7f,%.2f,%.2f,%u,%.2f,%d,%lu,%lu\n",
      static_cast<unsigned long>(packet.sequence),
      packet.nodeId,
      nodeLabel,
      routeLabel,
      packet.routeLength,
      static_cast<unsigned long>(packet.trackerUptimeMs),
      static_cast<unsigned long>(baseReceivedAtMs),
      packet.gpsFlags,
      gpsUtc,
      packet.latitudeE7 / 1.0e7,
      packet.longitudeE7 / 1.0e7,
      packet.altitudeCm / 100.0,
      packet.speedCentiKph / 100.0,
      packet.satellites,
      packet.hdopCenti / 100.0,
      rssi,
      static_cast<unsigned long>(missingSincePrevious),
      static_cast<unsigned long>(totalMissingPackets));
}

void sendAck(const DataPacket &data) {
  AckPacket ack{};
  ack.header = makeHeader<AckPacket>(PacketType::Ack);
  ack.nodeId = data.nodeId;
  ack.sequence = data.sequence;
  ack.routeLength = data.routeLength;
  ack.nextRouteIndex = data.routeLength == 0
                           ? -1
                           : static_cast<int8_t>(data.routeLength - 1);
  memcpy(ack.route, data.route, sizeof(ack.route));
  if (!sendBinaryPacket(&ack, sizeof(ack))) {
    Serial.println("PERINGATAN: Gagal mengirim ACK.");
  }
}

void handleDataPacket(const uint8_t *buffer, size_t size, int rssi) {
  if (size != sizeof(DataPacket)) {
    return;
  }
  DataPacket packet{};
  memcpy(&packet, buffer, sizeof(packet));
  if (packet.routeLength > MAX_RELAY_HOPS) {
    return;
  }

  const uint32_t baseReceivedAtMs = millis();
  sendAck(packet);

  NodeReceptionState *state = findOrCreateNodeState(packet.nodeId);
  const bool trackerRestarted = state != nullptr && state->hasLastSequence &&
                                packet.trackerUptimeMs < state->lastTrackerUptimeMs;
  const bool duplicate = state != nullptr && state->hasLastSequence &&
                         !trackerRestarted && packet.sequence <= state->lastSequence;

  char nodeLabel[24];
  char routeLabel[40];
  formatNodeLabel(packet.nodeId, nodeLabel, sizeof(nodeLabel));
  formatRoute(packet.route, packet.routeLength, routeLabel, sizeof(routeLabel));

  if (duplicate) {
    Serial.printf("Duplikat %s paket #%lu melalui %s; ACK tetap dikirim.\n",
                  nodeLabel, static_cast<unsigned long>(packet.sequence), routeLabel);
    return;
  }

  uint32_t missingSincePrevious = 0;
  if (state != nullptr && state->hasLastSequence && !trackerRestarted &&
      packet.sequence > state->lastSequence + 1) {
    missingSincePrevious = packet.sequence - state->lastSequence - 1;
    state->totalMissingPackets += missingSincePrevious;
  }

  Serial.printf("\n========== %s [ID %u] | PAKET #%lu ==========\n",
                nodeLabel, packet.nodeId,
                static_cast<unsigned long>(packet.sequence));
  Serial.printf("Jalur            : %s (%u relay)\n",
                routeLabel, packet.routeLength);
  Serial.printf("RSSI             : %d dBm\n", rssi);
  Serial.printf("Diterima uptime  : %lu ms\n",
                static_cast<unsigned long>(baseReceivedAtMs));
  if (missingSincePrevious > 0) {
    Serial.printf("Paket hilang     : %lu paket\n",
                  static_cast<unsigned long>(missingSincePrevious));
  }
  if (trackerRestarted) {
    Serial.println("Status           : tracker terdeteksi restart");
  }
  printGpsData(packet);
  Serial.println("Waktu perjalanan : menunggu laporan RTT dari tracker...");
  emitCsvData(packet, baseReceivedAtMs, rssi, missingSincePrevious,
              state != nullptr ? state->totalMissingPackets : 0);

  if (state != nullptr) {
    state->hasLastSequence = true;
    state->lastSequence = packet.sequence;
    state->lastTrackerUptimeMs = packet.trackerUptimeMs;
  }
  digitalWrite(LED_BUILTIN, !digitalRead(LED_BUILTIN));
}

void handleTimingPacket(const uint8_t *buffer, size_t size) {
  if (size != sizeof(TimingPacket)) {
    return;
  }
  TimingPacket packet{};
  memcpy(&packet, buffer, sizeof(packet));
  if (packet.routeLength > MAX_RELAY_HOPS ||
      (packet.routeLength > 0 && packet.nextRouteIndex < packet.routeLength)) {
    return;
  }

  char nodeLabel[24];
  char routeLabel[40];
  formatNodeLabel(packet.nodeId, nodeLabel, sizeof(nodeLabel));
  formatRoute(packet.route, packet.routeLength, routeLabel, sizeof(routeLabel));
  Serial.printf("Timing %s paket #%lu via %s: RTT %lu ms, satu arah ~%.1f ms\n",
                nodeLabel,
                static_cast<unsigned long>(packet.sequence),
                routeLabel,
                static_cast<unsigned long>(packet.roundTripTimeMs),
                packet.roundTripTimeMs / 2.0);
  Serial.printf("CSV_TIMING,%lu,%u,%s,%lu,%.1f\n",
                static_cast<unsigned long>(packet.sequence),
                packet.nodeId,
                nodeLabel,
                static_cast<unsigned long>(packet.roundTripTimeMs),
                packet.roundTripTimeMs / 2.0);
  Serial.println("================================\n");
}

void receiveAtBase() {
  uint8_t buffer[RECEIVE_BUFFER_SIZE];
  size_t size = 0;
  int rssi = 0;
  if (!receiveBinaryPacket(buffer, sizeof(buffer), size, rssi)) {
    return;
  }
  PacketHeader header{};
  if (!readAndValidateHeader(buffer, size, header)) {
    Serial.println("Paket asing/rusak diabaikan.");
    return;
  }
  if (header.type == PacketType::Data) {
    handleDataPacket(buffer, size, rssi);
  } else if (header.type == PacketType::Timing) {
    handleTimingPacket(buffer, size);
  }
}

#elif defined(NODE_ROLE_RELAY)

struct RelayCacheEntry {
  bool used;
  bool forwarded;
  bool ackSeen;
  uint16_t nodeId;
  uint32_t sequence;
  uint32_t forwardAtMs;
  uint32_t lastSeenMs;
  DataPacket packet;
};

RelayCacheEntry relayCache[RELAY_CACHE_SIZE]{};

RelayCacheEntry *findRelayEntry(uint16_t nodeId, uint32_t sequence) {
  for (RelayCacheEntry &entry : relayCache) {
    if (entry.used && entry.nodeId == nodeId && entry.sequence == sequence) {
      return &entry;
    }
  }
  return nullptr;
}

RelayCacheEntry *allocateRelayEntry() {
  RelayCacheEntry *oldest = &relayCache[0];
  for (RelayCacheEntry &entry : relayCache) {
    if (!entry.used) {
      return &entry;
    }
    if (entry.lastSeenMs < oldest->lastSeenMs) {
      oldest = &entry;
    }
  }
  return oldest;
}

void handleRelayData(const uint8_t *buffer, size_t size, int rssi) {
  if (size != sizeof(DataPacket)) {
    return;
  }
  DataPacket packet{};
  memcpy(&packet, buffer, sizeof(packet));
  if (packet.routeLength >= MAX_RELAY_HOPS ||
      routeContains(packet.route, packet.routeLength, RELAY_ID)) {
    return;
  }

  RelayCacheEntry *entry = findRelayEntry(packet.nodeId, packet.sequence);
  if (entry != nullptr) {
    entry->lastSeenMs = millis();
    return;
  }

  entry = allocateRelayEntry();
  *entry = {};
  entry->used = true;
  entry->nodeId = packet.nodeId;
  entry->sequence = packet.sequence;
  entry->packet = packet;
  entry->lastSeenMs = millis();
  entry->forwardAtMs = millis() + RELAY_FORWARD_DELAY_MS;

  char nodeLabel[24];
  formatNodeLabel(packet.nodeId, nodeLabel, sizeof(nodeLabel));
  Serial.printf("Dengar %s #%lu | RSSI %d; tunggu ACK base.\n",
                nodeLabel, static_cast<unsigned long>(packet.sequence), rssi);
}

void handleRelayAck(const uint8_t *buffer, size_t size) {
  if (size != sizeof(AckPacket)) {
    return;
  }
  AckPacket ack{};
  memcpy(&ack, buffer, sizeof(ack));
  if (ack.routeLength > MAX_RELAY_HOPS) {
    return;
  }

  RelayCacheEntry *entry = findRelayEntry(ack.nodeId, ack.sequence);
  if (entry != nullptr) {
    entry->ackSeen = true;
    entry->lastSeenMs = millis();
  }

  bool shouldForward = false;
  AckPacket forwardedAck = ack;
  if (ack.routeLength > 0 && ack.nextRouteIndex >= 0 &&
      ack.nextRouteIndex < static_cast<int8_t>(ack.routeLength) &&
      ack.route[ack.nextRouteIndex] == RELAY_ID) {
    forwardedAck.nextRouteIndex--;
    shouldForward = true;
  } else if (ack.routeLength == 0 && entry != nullptr) {
    // Base menerima langsung. Relay tetap mengulang ACK agar tracker yang berada
    // di batas jangkauan mempunyai kesempatan kedua untuk mendengarnya.
    forwardedAck.routeLength = 1;
    forwardedAck.route[0] = RELAY_ID;
    forwardedAck.nextRouteIndex = -1;
    shouldForward = true;
  }

  if (shouldForward) {
    delay(RELAY_ACK_FORWARD_DELAY_MS);
    sendBinaryPacket(&forwardedAck, sizeof(forwardedAck));
    Serial.printf("Teruskan ACK node %u paket #%lu ke arah pendaki.\n",
                  ack.nodeId, static_cast<unsigned long>(ack.sequence));
  }
}

void handleRelayTiming(const uint8_t *buffer, size_t size) {
  if (size != sizeof(TimingPacket)) {
    return;
  }
  TimingPacket timing{};
  memcpy(&timing, buffer, sizeof(timing));
  if (timing.routeLength == 0 || timing.routeLength > MAX_RELAY_HOPS ||
      timing.nextRouteIndex >= timing.routeLength ||
      timing.route[timing.nextRouteIndex] != RELAY_ID) {
    return;
  }

  timing.nextRouteIndex++;
  sendBinaryPacket(&timing, sizeof(timing));
  Serial.printf("Teruskan timing node %u paket #%lu ke arah base.\n",
                timing.nodeId, static_cast<unsigned long>(timing.sequence));
}

void receiveAtRelay() {
  uint8_t buffer[RECEIVE_BUFFER_SIZE];
  size_t size = 0;
  int rssi = 0;
  if (!receiveBinaryPacket(buffer, sizeof(buffer), size, rssi)) {
    return;
  }
  PacketHeader header{};
  if (!readAndValidateHeader(buffer, size, header)) {
    return;
  }
  if (header.type == PacketType::Data) {
    handleRelayData(buffer, size, rssi);
  } else if (header.type == PacketType::Ack) {
    handleRelayAck(buffer, size);
  } else if (header.type == PacketType::Timing) {
    handleRelayTiming(buffer, size);
  }
}

void processRelayQueue() {
  const uint32_t now = millis();
  for (RelayCacheEntry &entry : relayCache) {
    if (!entry.used) {
      continue;
    }
    if (now - entry.lastSeenMs > RELAY_CACHE_TTL_MS) {
      entry = {};
      continue;
    }
    if (entry.ackSeen || entry.forwarded ||
        static_cast<int32_t>(now - entry.forwardAtMs) < 0) {
      continue;
    }

    DataPacket forwarded = entry.packet;
    forwarded.route[forwarded.routeLength++] = RELAY_ID;
    if (sendBinaryPacket(&forwarded, sizeof(forwarded))) {
      entry.forwarded = true;
      entry.lastSeenMs = now;
      Serial.printf("Tidak ada ACK langsung; relay %d meneruskan node %u paket #%lu.\n",
                    RELAY_ID, entry.nodeId,
                    static_cast<unsigned long>(entry.sequence));
    } else {
      entry.forwardAtMs = now + 1000;
    }
  }
}

#endif

}  // namespace

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, LOW);
  Serial.begin(115200);
  delay(1000);

#if defined(NODE_ROLE_TRACKER)
  char nodeLabel[24];
  formatNodeLabel(NODE_ID, nodeLabel, sizeof(nodeLabel));
  Serial.printf("\n=== %s [ID %d]: GPS + LoRa ===\n", nodeLabel, NODE_ID);
  gpsSerial.begin(GPS_BAUD_RATE, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);
  Serial.printf("GPS UART2: RX=%d, TX=%d, baud=%d\n",
                GPS_RX_PIN, GPS_TX_PIN, GPS_BAUD_RATE);
  initializeDisplay();
#elif defined(NODE_ROLE_RELAY)
  Serial.printf("\n=== NODE RELAY [ID %d]: LoRa store-and-forward ===\n", RELAY_ID);
#elif defined(NODE_ROLE_BASE)
  Serial.println("\n=== NODE BASE: penerima langsung/relay ===");
#endif

  loraReady = initializeLoRa();
}

void loop() {
#if defined(NODE_ROLE_TRACKER)
  feedGpsParser();
#endif

  if (!loraReady) {
    delay(2000);
    loraReady = initializeLoRa();
    return;
  }

#if defined(NODE_ROLE_TRACKER)
  const uint32_t now = millis();
  if (now - lastSendTime >= LORA_SEND_INTERVAL_MS) {
    lastSendTime = now;
    transmitGpsData();
  }
#elif defined(NODE_ROLE_RELAY)
  receiveAtRelay();
  processRelayQueue();
#elif defined(NODE_ROLE_BASE)
  receiveAtBase();
#endif
}
