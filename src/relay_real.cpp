// Firmware node RELAY — mode REAL untuk pemakaian lapangan/pegunungan. Dipakai
// bersama pendaki_real + base_real. (relay.cpp adalah versi sederhana untuk uji
// bersama varian _optimized; file ini TIDAK mengubah relay.cpp.)
// Dengar paket pendaki, teruskan ke base kalau tidak ada
// ACK langsung dalam RELAY_FORWARD_DELAY_MS (+ acak). Forward DIBATALKAN kalau:
//   1. ACK base untuk paket itu terdengar (base sudah menerima langsung), atau
//   2. relay lain sudah meneruskan paket yang sama (salinan dengan rute lebih
//      panjang terdengar) - supaya dua relay tidak mengirim dobel.
// Waktu forward diacak (RELAY_FORWARD_JITTER_MS) supaya dua relay tidak memancar
// bersamaan. Entri cache yang sudah selesai diusir lebih dulu daripada yang masih
// menunggu forward.
// CATATAN: kalau base yang dipakai adalah base_optimized.cpp (fire-and-forget,
// tidak pernah kirim ACK), relay akan SELALU meneruskan tiap paket setelah
// delay itu - logika "batalkan kalau dengar ACK" cuma aktif dengan base_real.cpp
// (lihat MODE_OPTIMIZED_VS_REAL.md).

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

// Modul LoRa EBYTE E220-900T22D bicara lewat UART (bukan SPI). Dipetakan ke
// UART1 ESP32 lewat GPIO matrix sehingga bisa memakai pin bebas di config.h.
HardwareSerial loraSerial(1);
// Perhatian: konstruktor library ini menamai parameter pertama "txE220pin" tapi
// artinya pin ESP32 yang tersambung ke jalur TX E220 (jadi pin RX di sisi ESP32),
// dan parameter kedua "rxE220pin" adalah pin ESP32 yang tersambung ke jalur RX
// E220 (pin TX di sisi ESP32). Urutan sebenarnya: (pin RX ESP32, pin TX ESP32, ...).
LoRa_E220 e220(LORA_RX_PIN, LORA_TX_PIN, &loraSerial, LORA_AUX_PIN, LORA_M0_PIN,
               LORA_M1_PIN, LORA_UART_BAUD_RATE);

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

RelayCacheEntry relayCache[RELAY_REAL_CACHE_SIZE]{};

void formatNodeLabel(uint16_t nodeId, char *buffer, size_t bufferSize) {
  if (nodeId >= 1 && nodeId <= 26) {
    snprintf(buffer, bufferSize, "Pendaki %c", 'A' + nodeId - 1);
  } else {
    snprintf(buffer, bufferSize, "Node %u", nodeId);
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
  configuration.OPTION.transmissionPower = POWER_22;  // maksimum, konsisten dengan mode real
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
//
// Relay bisa menerima Data/Ack/Timing yang ukurannya beda-beda, jadi ukuran
// paket tidak ditebak di muka: cari 4-byte MAGIC dulu dengan menggeser
// jendela byte demi byte, baca PacketHeader (yang punya field totalSize),
// baru tahu berapa byte sisanya perlu dibaca. Ini juga otomatis menyinkronkan
// ulang kalau sebelumnya sempat salah potong, alih-alih permanen bergeser.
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

RelayCacheEntry *findRelayEntry(uint16_t nodeId, uint32_t sequence) {
  for (RelayCacheEntry &entry : relayCache) {
    if (entry.used && entry.nodeId == nodeId && entry.sequence == sequence) {
      return &entry;
    }
  }
  return nullptr;
}

RelayCacheEntry *allocateRelayEntry() {
  RelayCacheEntry *oldestAny = &relayCache[0];
  RelayCacheEntry *oldestHandled = nullptr;
  for (RelayCacheEntry &entry : relayCache) {
    if (!entry.used) {
      return &entry;
    }
    if (entry.lastSeenMs < oldestAny->lastSeenMs) {
      oldestAny = &entry;
    }
    const bool handled = entry.ackSeen || entry.forwarded;
    if (handled &&
        (oldestHandled == nullptr || entry.lastSeenMs < oldestHandled->lastSeenMs)) {
      oldestHandled = &entry;
    }
  }
  return oldestHandled != nullptr ? oldestHandled : oldestAny;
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
    // Paket yang sama terdengar lagi dengan rute lebih panjang = relay lain sudah
    // meneruskannya lebih dulu; batalkan forward kita supaya tidak dobel.
    if (!entry->forwarded && packet.routeLength > entry->packet.routeLength) {
      entry->forwarded = true;
      Serial.printf("Relay lain sudah meneruskan node %u paket #%lu; batalkan forward.\n",
                    packet.nodeId, static_cast<unsigned long>(packet.sequence));
    }
    return;
  }

  entry = allocateRelayEntry();
  *entry = {};
  entry->used = true;
  entry->nodeId = packet.nodeId;
  entry->sequence = packet.sequence;
  entry->packet = packet;
  entry->lastSeenMs = millis();
  entry->forwardAtMs = millis() + RELAY_FORWARD_DELAY_MS +
                       static_cast<uint32_t>(random(0, RELAY_FORWARD_JITTER_MS + 1));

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
  uint32_t forwardDelayMs = RELAY_ACK_FORWARD_DELAY_MS;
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
    // Ulangan "kesempatan kedua" bisa dilakukan beberapa relay sekaligus: diacak
    // supaya tidak saling menabrak. ACK yang memang dialamatkan ke relay ini
    // (jalur di atas) tetap cepat karena hanya satu relay yang mengirimnya.
    forwardDelayMs += static_cast<uint32_t>(random(0, RELAY_ACK_JITTER_MS + 1));
  }

  if (shouldForward) {
    delay(forwardDelayMs);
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
    if (now - entry.lastSeenMs > RELAY_REAL_CACHE_TTL_MS) {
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

}  // namespace

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, LOW);
  Serial.begin(115200);
  delay(1000);

  Serial.printf("\n=== NODE RELAY (mode REAL) [ID %d]: LoRa store-and-forward ===\n", RELAY_ID);

  loraReady = initializeLoRa();
}

void loop() {
  if (!loraReady) {
    delay(2000);
    loraReady = initializeLoRa();
    return;
  }

  receiveAtRelay();
  processRelayQueue();
}
