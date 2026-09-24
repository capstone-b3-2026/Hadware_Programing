// Firmware node PENDAKI (tracker) — mode REAL untuk pemakaian lapangan
// sungguhan (bukan uji kekuatan maksimum). Beda dari pendaki_optimized.cpp
// (mode fire-and-forget tanpa ACK untuk uji throughput):
//   - Kirim GPS berkala rata-rata tiap LORA_SEND_INTERVAL_MS, diacak +-
//     LORA_SEND_JITTER_PERCENT supaya beberapa pendaki tidak terus-menerus
//     memancar bersamaan (interval tetap = tabrakan berulang di pola yang sama).
//   - Menunggu ACK dari base dan menghitung RTT.
//   - Kalau ACK tidak datang: coba ulang CEPAT (LORA_RETRY_MIN/MAX_MS) dengan
//     data GPS TERBARU (nomor urut baru, bukan mengirim ulang data basi),
//     maksimal LORA_FAST_RETRY_COUNT kali berturut-turut. Setelah itu kembali
//     ke interval normal supaya baterai tidak habis menembak ke area tanpa sinyal.
//   - Daya pancar POWER_22 (maksimum) dan LBT (dengar kanal dulu) supaya
//     jangkauan maksimal di NLOS dan tabrakan berkurang.
//   - Karena ACK aktif, relay_real.cpp ikut berfungsi (meneruskan kalau ACK base
//     tidak terdengar).
//
// PENTING: firmware ini BELUM di-flash ke hardware sampai pengujian NLOS
// (non-line-of-sight, terrain/vegetasi) selesai dilakukan dengan mode
// fire-and-forget dulu. Lihat README bagian "Mode real".

#include <Arduino.h>
#include <LoRa_E220.h>
#include <TinyGPSPlus.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <math.h>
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
LoRa_E220 e220(LORA_RX_PIN, LORA_TX_PIN, &loraSerial, LORA_AUX_PIN, LORA_M0_PIN,
               LORA_M1_PIN, LORA_UART_BAUD_RATE);

TinyGPSPlus gps;
HardwareSerial gpsSerial(2);
uint32_t nextSequence = 1;
uint32_t nextSendDueMs = LORA_SEND_INTERVAL_MS;
uint8_t consecutiveAckFailures = 0;

Adafruit_SSD1306 display(OLED_SCREEN_WIDTH, OLED_SCREEN_HEIGHT, &Wire, -1);
bool displayReady = false;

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

// Modul E220 menambahkan satu byte RSSI mentah di akhir setiap paket yang
// diterima (TRANSMISSION_MODE.enableRSSI diaktifkan di initializeLoRa()).
// dBm = byte - 256, sesuai konvensi modul EBYTE.
//
// Beda dari versi fire-and-forget: di mode real, pendaki bisa menerima
// AckPacket yang ukurannya BEDA dari DataPacket, jadi ukuran paket tidak bisa
// ditebak di muka. Fungsi ini mencari 4-byte MAGIC dulu, baca PacketHeader
// (yang punya field totalSize), baru tahu berapa byte sisanya perlu dibaca -
// bukan menerka ukuran tetap seperti versi fire-and-forget.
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

void sendTimingReport(uint32_t sequence, uint32_t rttMs, const AckPacket &ack) {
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

bool waitForAck(const DataPacket &packet, uint32_t sendStartedAt) {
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
    return true;
  }

  Serial.printf("ACK #%lu tidak diterima dalam %lu ms.\n",
                static_cast<unsigned long>(sequence),
                static_cast<unsigned long>(LORA_ACK_TIMEOUT_MS));
  updateTrackerDisplay(packet, false, 0, 0, "");
  return false;
}

uint32_t randomBetween(uint32_t minMs, uint32_t maxMs) {
  return minMs + static_cast<uint32_t>(random(0, static_cast<long>(maxMs - minMs) + 1));
}

// Berhasil -> interval normal berjitter. Gagal -> beberapa kali coba ulang cepat
// (data baru, bukan kirim ulang yang basi), lalu kembali ke interval normal.
uint32_t scheduleNextSendDelayMs(bool ackReceived) {
  if (ackReceived) {
    consecutiveAckFailures = 0;
  } else if (consecutiveAckFailures < 255) {
    consecutiveAckFailures++;
  }
  if (!ackReceived && consecutiveAckFailures <= LORA_FAST_RETRY_COUNT) {
    return randomBetween(LORA_RETRY_MIN_MS, LORA_RETRY_MAX_MS);
  }
  const uint32_t spread = LORA_SEND_INTERVAL_MS * LORA_SEND_JITTER_PERCENT / 100UL;
  return randomBetween(LORA_SEND_INTERVAL_MS - spread, LORA_SEND_INTERVAL_MS + spread);
}

void transmitGpsData() {
  const uint32_t sequence = nextSequence++;
  const DataPacket packet = createDataPacket(sequence);
  printTrackerPacket(packet);
  const uint32_t sendStartedAt = millis();
  bool ackReceived = false;
  if (sendBinaryPacket(&packet, sizeof(packet))) {
    digitalWrite(LED_BUILTIN, !digitalRead(LED_BUILTIN));
    ackReceived = waitForAck(packet, sendStartedAt);
  } else {
    Serial.println("Pengiriman paket data gagal.");
  }

  const uint32_t delayMs = scheduleNextSendDelayMs(ackReceived);
  nextSendDueMs = millis() + delayMs;
  Serial.printf("Kirim berikutnya dalam %lu ms (gagal berturut-turut: %u)\n",
                static_cast<unsigned long>(delayMs), consecutiveAckFailures);
}

}  // namespace

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, LOW);
  Serial.begin(115200);
  delay(1000);

  char nodeLabel[24];
  formatNodeLabel(NODE_ID, nodeLabel, sizeof(nodeLabel));
  Serial.printf("\n=== %s [ID %d] (mode REAL): GPS + LoRa ===\n", nodeLabel, NODE_ID);
  gpsSerial.begin(GPS_BAUD_RATE, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);
  Serial.printf("GPS UART2: RX=%d, TX=%d, baud=%d\n",
                GPS_RX_PIN, GPS_TX_PIN, GPS_BAUD_RATE);
  initializeDisplay();

  loraReady = initializeLoRa();
}

void loop() {
  feedGpsParser();

  if (!loraReady) {
    delay(2000);
    loraReady = initializeLoRa();
    return;
  }

  if (static_cast<int32_t>(millis() - nextSendDueMs) >= 0) {
    transmitGpsData();
  }
}
