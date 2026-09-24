// Firmware node RELAY — versi OPTIMIZED, untuk uji bersama pendaki_optimized +
// base_optimized (fire-and-forget: tidak ada ACK sama sekali di tier ini).
//
// Beda dari relay.cpp dan relay_real.cpp: tidak menunggu ACK base (yang tidak
// pernah datang), jadi tiap paket data BARU langsung diteruskan setelah jeda
// LORA_MIN_SEND_GAP_MS (nilai yang sama dengan pendaki_optimized, sudah diuji
// supaya RSSI di penerima valid), dengan RELAY_ID ditambahkan ke rute. Daya
// pancar POWER_22, LBT mati, Serial dipangkas satu baris per paket - sama
// seperti tier optimized lainnya.
//
// Konsekuensi: kalau base juga menjangkau hiker langsung, base menerima dua
// salinan tiap paket. base_optimized membuang salinan kedua lewat nomor urut
// (dianggap duplikat), jadi CSV tidak dobel. ACK/Timing tidak ditangani sama
// sekali di sini.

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

bool loraReady = false;

HardwareSerial loraSerial(1);
// Konstruktor library ini menamai parameter pertama "txE220pin" tapi artinya pin
// ESP32 yang tersambung ke jalur TX E220 (pin RX di sisi ESP32); urutan sebenarnya:
// (pin RX ESP32, pin TX ESP32, ...).
LoRa_E220 e220(LORA_RX_PIN, LORA_TX_PIN, &loraSerial, LORA_AUX_PIN, LORA_M0_PIN,
               LORA_M1_PIN, LORA_UART_BAUD_RATE);

struct RelayCacheEntry {
  bool used;
  uint16_t nodeId;
  uint32_t sequence;
  uint32_t lastSeenMs;
};

RelayCacheEntry relayCache[RELAY_CACHE_SIZE]{};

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
  configuration.OPTION.transmissionPower = POWER_22;  // maksimum, konsisten dengan tier lain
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

bool sendBinaryPacket(const void *packet, size_t packetSize) {
  const ResponseStatus result = e220.sendMessage(packet, static_cast<uint8_t>(packetSize));
  return result.code == E220_SUCCESS;
}

// Modul E220 menambahkan satu byte RSSI mentah di akhir setiap paket yang
// diterima. dBm = byte - 256. Cari 4-byte MAGIC dulu dengan menggeser jendela
// byte demi byte, baca PacketHeader (field totalSize), baru tahu sisa byte yang
// perlu dibaca - otomatis menyinkronkan ulang kalau sempat salah potong.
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

RelayCacheEntry *findRelayEntry(uint16_t nodeId, uint32_t sequence, uint32_t now) {
  for (RelayCacheEntry &entry : relayCache) {
    if (entry.used && entry.nodeId == nodeId && entry.sequence == sequence &&
        now - entry.lastSeenMs <= RELAY_CACHE_TTL_MS) {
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

// Paket baru diteruskan langsung (tanpa menunggu ACK). Cache cuma mencegah
// paket yang sama diteruskan dua kali; karena tidak ada yang "menunggu", entri
// lama yang terusir tidak berbahaya.
void forwardDataPacket(const uint8_t *buffer, size_t size, int rssi) {
  if (size != sizeof(DataPacket)) {
    return;
  }
  DataPacket packet{};
  memcpy(&packet, buffer, sizeof(packet));
  if (packet.routeLength >= MAX_RELAY_HOPS ||
      routeContains(packet.route, packet.routeLength, RELAY_ID)) {
    return;
  }

  const uint32_t now = millis();
  RelayCacheEntry *entry = findRelayEntry(packet.nodeId, packet.sequence, now);
  if (entry != nullptr) {
    entry->lastSeenMs = now;
    return;
  }
  entry = allocateRelayEntry();
  *entry = {};
  entry->used = true;
  entry->nodeId = packet.nodeId;
  entry->sequence = packet.sequence;
  entry->lastSeenMs = now;

  delay(LORA_MIN_SEND_GAP_MS);
  packet.route[packet.routeLength++] = RELAY_ID;
  if (sendBinaryPacket(&packet, sizeof(packet))) {
    Serial.printf("R%d fwd node %u #%lu rssi %d\n", RELAY_ID, packet.nodeId,
                  static_cast<unsigned long>(packet.sequence), rssi);
    digitalWrite(LED_BUILTIN, !digitalRead(LED_BUILTIN));
  } else {
    Serial.printf("R%d gagal forward node %u #%lu\n", RELAY_ID, packet.nodeId,
                  static_cast<unsigned long>(packet.sequence));
  }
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
    forwardDataPacket(buffer, size, rssi);
  }
}

}  // namespace

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, LOW);
  Serial.begin(115200);
  delay(1000);

  Serial.printf("\n=== NODE RELAY (mode OPTIMIZED) [ID %d]: forward langsung tanpa ACK ===\n",
                RELAY_ID);

  loraReady = initializeLoRa();
}

void loop() {
  if (!loraReady) {
    delay(2000);
    loraReady = initializeLoRa();
    return;
  }

  receiveAtRelay();
}
