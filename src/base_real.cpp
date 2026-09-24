// Firmware node BASE — mode REAL untuk pemakaian lapangan sungguhan (bukan
// uji kekuatan maksimum). Beda dari base.cpp/base_optimized.cpp (mode
// fire-and-forget, tidak pernah kirim ACK):
//   - Mengirim ACK balik ke pendaki untuk tiap DataPacket yang diterima, dan
//     menerima laporan RTT (TimingPacket) balik dari pendaki.
//   - Karena ACK aktif lagi, fitur relay (relay_real.cpp mendengarkan ACK ini)
//     ikut berfungsi kembali.
//   - Daya pancar di-set ke POWER_22 (22 dBm, maksimum modul E220-900T22D)
//     supaya jangkauan maksimal saat sinyal harus menembus/melewati
//     terrain atau vegetasi (NLOS).
//
// PENTING: firmware ini BELUM di-flash ke hardware sampai pengujian NLOS
// (non-line-of-sight, terrain/vegetasi) selesai dilakukan dengan mode
// fire-and-forget dulu. Lihat README bagian "Mode real".

#include <Arduino.h>
#include <LoRa_E220.h>
#include <string.h>

#include "config.h"
#include "protocol.h"

#ifndef LED_BUILTIN
#define LED_BUILTIN 2
#endif

using namespace RadioProtocol;

namespace {

constexpr size_t RECEIVE_BUFFER_SIZE = 160;
constexpr size_t MAX_TRACKED_NODES = 26;

bool loraReady = false;

HardwareSerial loraSerial(1);
LoRa_E220 e220(LORA_RX_PIN, LORA_TX_PIN, &loraSerial, LORA_AUX_PIN, LORA_M0_PIN,
               LORA_M1_PIN, LORA_UART_BAUD_RATE);

struct NodeReceptionState {
  bool used;
  uint16_t nodeId;
  bool hasLastSequence;
  uint32_t lastSequence;
  uint32_t lastTrackerUptimeMs;
  uint32_t totalMissingPackets;
};

NodeReceptionState nodeStates[MAX_TRACKED_NODES]{};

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
  configuration.OPTION.transmissionPower = POWER_22;  // maksimum, mode real untuk jangkauan NLOS
  configuration.TRANSMISSION_MODE.fixedTransmission = FT_TRANSPARENT_TRANSMISSION;
  configuration.TRANSMISSION_MODE.enableRSSI = RSSI_ENABLED;
  configuration.TRANSMISSION_MODE.enableLBT = LORA_ENABLE_LBT ? LBT_ENABLED : LBT_DISABLED;
  configuration.TRANSMISSION_MODE.WORPeriod = WOR_2000_011;

  ResponseStatus setResult =
      e220.setConfiguration(configuration, WRITE_CFG_PWR_DWN_SAVE);
  if (setResult.code != E220_SUCCESS) {
    Serial.printf("GAGAL menulis konfigurasi LoRa: %s\n",
                  setResult.getResponseDescription().c_str());
    return false;
  }

  e220.setMode(MODE_0_NORMAL);

  Serial.printf("LoRa siap: %s, baud UART %lu, daya 22 dBm (maksimum)\n",
                configuration.getChannelDescription().c_str(),
                static_cast<unsigned long>(LORA_UART_BAUD_RATE));
  return true;
}

bool sendBinaryPacket(const void *packet, size_t packetSize) {
  const ResponseStatus result = e220.sendMessage(packet, static_cast<uint8_t>(packetSize));
  return result.code == E220_SUCCESS;
}

// Sama seperti pendaki_real.cpp: base di mode real bisa menerima DataPacket
// ATAU TimingPacket yang ukurannya beda, jadi ukuran paket dibaca dari field
// totalSize di PacketHeader setelah header terbaca, bukan ditebak di muka.
bool receiveBinaryPacket(uint8_t *buffer, size_t capacity, size_t &receivedSize,
                         int &rssi) {
  if (loraSerial.available() <= 0) {
    return false;
  }

  uint8_t window[sizeof(uint32_t)] = {0, 0, 0, 0};
  const uint32_t syncStartedAt = millis();
  bool synced = false;
  while (millis() - syncStartedAt <= LORA_RECEIVE_SETTLE_MS * 10) {
    if (loraSerial.available() <= 0) {
      delay(1);
      continue;
    }
    memmove(window, window + 1, sizeof(window) - 1);
    window[sizeof(window) - 1] = static_cast<uint8_t>(loraSerial.read());
    uint32_t candidate;
    memcpy(&candidate, window, sizeof(candidate));
    if (candidate == MAGIC) {
      synced = true;
      break;
    }
  }
  if (!synced) {
    return false;
  }

  memcpy(buffer, window, sizeof(window));
  receivedSize = sizeof(window);

  const uint32_t headerWaitStartedAt = millis();
  while (receivedSize < sizeof(PacketHeader)) {
    if (loraSerial.available() > 0) {
      buffer[receivedSize++] = static_cast<uint8_t>(loraSerial.read());
    } else if (millis() - headerWaitStartedAt > LORA_RECEIVE_SETTLE_MS) {
      return false;
    }
  }

  PacketHeader header{};
  memcpy(&header, buffer, sizeof(header));
  if (header.magic != MAGIC || header.version != VERSION ||
      header.totalSize < sizeof(PacketHeader) ||
      static_cast<size_t>(header.totalSize) + 1 > capacity) {
    return false;
  }

  const size_t totalNeeded = static_cast<size_t>(header.totalSize) + 1;
  const uint32_t payloadWaitStartedAt = millis();
  while (receivedSize < totalNeeded) {
    if (loraSerial.available() > 0) {
      buffer[receivedSize++] = static_cast<uint8_t>(loraSerial.read());
    } else if (millis() - payloadWaitStartedAt > LORA_RECEIVE_SETTLE_MS) {
      return false;
    }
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

}  // namespace

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, LOW);
  Serial.begin(115200);
  delay(1000);

  Serial.println("\n=== NODE BASE (mode REAL): penerima langsung/relay ===");

  loraReady = initializeLoRa();
}

void loop() {
  if (!loraReady) {
    delay(2000);
    loraReady = initializeLoRa();
    return;
  }

  receiveAtBase();
}
