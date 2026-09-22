// Firmware node BASE — versi OPTIMASI KECEPATAN.
// Sama persis dengan base.cpp (protokol, CSV_DATA, deteksi paket hilang/
// duplikat semuanya identik), HANYA beda di jumlah teks yang dicetak ke
// Serial tiap paket: versi dasar mencetak blok ~10 baris manusiawi per
// paket (Serial.printf sebanyak itu memakan waktu di 115200 baud, yang
// berarti base baru sempat balik membaca UART LoRa setelah semua itu
// selesai dikirim). Versi ini memangkas jadi SATU baris ringkasan + baris
// CSV_DATA saja, supaya base lebih cepat siap menerima paket berikutnya.
// Pakai ini untuk membandingkan apakah packet-loss saat pendaki kirim
// tanpa jeda berkurang dibanding base.cpp. RSSI tetap tidak bisa diperbaiki
// dari sisi ini karena itu keterbatasan modul E220, bukan soal kecepatan kode.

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
  configuration.OPTION.transmissionPower = POWER_22;  // maksimum, konsisten dengan mode real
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

  Serial.printf("LoRa siap: %s, baud UART %lu, daya 22 dBm (maksimum)\n",
                configuration.getChannelDescription().c_str(),
                static_cast<unsigned long>(LORA_UART_BAUD_RATE));
  return true;
}

// Sama persis dengan base.cpp — lihat komentar di sana untuk penjelasan
// kenapa perlu resync lewat pencarian MAGIC byte demi byte.
bool receiveBinaryPacket(uint8_t *buffer, size_t capacity, size_t expectedPacketSize,
                         size_t &receivedSize, int &rssi) {
  const size_t totalNeeded = expectedPacketSize + 1;
  if (loraSerial.available() <= 0 || totalNeeded > capacity ||
      totalNeeded < sizeof(uint32_t)) {
    return false;
  }

  uint8_t magicWindow[sizeof(uint32_t)] = {0, 0, 0, 0};
  const uint32_t syncStartedAt = millis();
  bool synced = false;
  while (millis() - syncStartedAt <= LORA_RECEIVE_SETTLE_MS * 10) {
    if (loraSerial.available() <= 0) {
      delay(1);
      continue;
    }
    memmove(magicWindow, magicWindow + 1, sizeof(magicWindow) - 1);
    magicWindow[sizeof(magicWindow) - 1] = static_cast<uint8_t>(loraSerial.read());
    uint32_t candidate;
    memcpy(&candidate, magicWindow, sizeof(candidate));
    if (candidate == MAGIC) {
      synced = true;
      break;
    }
  }
  if (!synced) {
    return false;
  }

  memcpy(buffer, magicWindow, sizeof(magicWindow));
  receivedSize = sizeof(magicWindow);

  const uint32_t waitStartedAt = millis();
  while (receivedSize < totalNeeded) {
    if (loraSerial.available() > 0) {
      buffer[receivedSize++] = static_cast<uint8_t>(loraSerial.read());
    } else if (millis() - waitStartedAt > LORA_RECEIVE_SETTLE_MS) {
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

// Versi ringkas: cuma satu baris status + satu baris CSV_DATA per paket,
// dibanding versi dasar yang mencetak blok ~10 baris. Deteksi duplikat/
// paket hilang/tracker-restart tetap jalan sama persis, cuma pesannya
// dipendekkan.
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

  NodeReceptionState *state = findOrCreateNodeState(packet.nodeId);
  const bool trackerRestarted = state != nullptr && state->hasLastSequence &&
                                packet.trackerUptimeMs < state->lastTrackerUptimeMs;
  const bool duplicate = state != nullptr && state->hasLastSequence &&
                         !trackerRestarted && packet.sequence <= state->lastSequence;
  if (duplicate) {
    return;  // tidak perlu dicetak sama sekali di mode ringkas
  }

  uint32_t missingSincePrevious = 0;
  if (state != nullptr && state->hasLastSequence && !trackerRestarted &&
      packet.sequence > state->lastSequence + 1) {
    missingSincePrevious = packet.sequence - state->lastSequence - 1;
    state->totalMissingPackets += missingSincePrevious;
  }

  char nodeLabel[24];
  formatNodeLabel(packet.nodeId, nodeLabel, sizeof(nodeLabel));
  Serial.printf("#%lu %s RSSI%d%s%s\n",
                static_cast<unsigned long>(packet.sequence), nodeLabel, rssi,
                missingSincePrevious > 0 ? " HILANG" : "",
                trackerRestarted ? " RESTART" : "");
  emitCsvData(packet, baseReceivedAtMs, rssi, missingSincePrevious,
              state != nullptr ? state->totalMissingPackets : 0);

  if (state != nullptr) {
    state->hasLastSequence = true;
    state->lastSequence = packet.sequence;
    state->lastTrackerUptimeMs = packet.trackerUptimeMs;
  }
  digitalWrite(LED_BUILTIN, !digitalRead(LED_BUILTIN));
}

void receiveAtBase() {
  uint8_t buffer[RECEIVE_BUFFER_SIZE];
  size_t size = 0;
  int rssi = 0;
  if (!receiveBinaryPacket(buffer, sizeof(buffer), sizeof(DataPacket), size, rssi)) {
    return;
  }
  PacketHeader header{};
  if (!readAndValidateHeader(buffer, size, header)) {
    return;  // tidak dicetak di mode ringkas, supaya tidak menambah beban Serial
  }
  if (header.type == PacketType::Data) {
    handleDataPacket(buffer, size, rssi);
  }
}

}  // namespace

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, LOW);
  Serial.begin(115200);
  delay(1000);

  Serial.println("\n=== NODE BASE (mode ringkas): penerima langsung/relay ===");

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
