// Firmware node PENDAKI (tracker) — versi OPTIMASI KECEPATAN.
// Sama persis dengan pendaki.cpp (paket yang dikirim identik byte per byte),
// HANYA beda di dua hal yang menambah waktu tiap siklus kirim:
//   1. Serial.printf per paket dipangkas jadi satu baris pendek (bukan blok
//      berisi lat/lon/sat/HDOP).
//   2. Layar OLED (transaksi I2C, makan waktu ~10-20ms) tidak digambar ulang
//      TIAP paket, cukup tiap DISPLAY_UPDATE_EVERY_N paket.
// Tujuannya menekan waktu antara satu sendMessage() dan sendMessage()
// berikutnya, untuk melihat apakah itu ikut menyumbang packet-loss saat
// pengiriman tanpa jeda (dibandingkan dengan hasil base_optimized.cpp).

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

constexpr uint32_t DISPLAY_UPDATE_EVERY_N = 5;

bool loraReady = false;

HardwareSerial loraSerial(1);
LoRa_E220 e220(LORA_RX_PIN, LORA_TX_PIN, &loraSerial, LORA_AUX_PIN, LORA_M0_PIN,
               LORA_M1_PIN, LORA_UART_BAUD_RATE);

TinyGPSPlus gps;
HardwareSerial gpsSerial(2);
uint32_t nextSequence = 1;

Adafruit_SSD1306 display(OLED_SCREEN_WIDTH, OLED_SCREEN_HEIGHT, &Wire, -1);
bool displayReady = false;

void formatNodeLabel(uint16_t nodeId, char *buffer, size_t bufferSize) {
  if (nodeId >= 1 && nodeId <= 26) {
    snprintf(buffer, bufferSize, "Pendaki %c", 'A' + nodeId - 1);
  } else {
    snprintf(buffer, bufferSize, "Node %u", nodeId);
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
  configuration.OPTION.transmissionPower = POWER_22;  // diturunkan dari 22 dBm: kurangi beban arus (GPS ter-reset)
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

  Serial.printf("LoRa siap: %s, baud UART %lu, daya 10 dBm\n",
                configuration.getChannelDescription().c_str(),
                static_cast<unsigned long>(LORA_UART_BAUD_RATE));
  return true;
}

bool sendBinaryPacket(const void *packet, size_t packetSize) {
  const ResponseStatus result = e220.sendMessage(packet, static_cast<uint8_t>(packetSize));
  return result.code == E220_SUCCESS;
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

void updateTrackerDisplay(const DataPacket &packet) {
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

  display.display();
}

// Fire-and-forget + dipangkas: cetak Serial satu baris saja, dan layar OLED
// cuma digambar ulang tiap DISPLAY_UPDATE_EVERY_N paket (transaksi I2C-nya
// lumayan makan waktu kalau dilakukan tiap paket saat kirim tanpa jeda).
// Jeda LORA_MIN_SEND_GAP_MS tetap dipertahankan (lihat config.h) supaya RSSI
// di sisi penerima tidak jadi nilai sampah - lihat pendaki.cpp untuk detail.
void transmitGpsData() {
  const uint32_t sequence = nextSequence++;
  const DataPacket packet = createDataPacket(sequence);
  if (!sendBinaryPacket(&packet, sizeof(packet))) {
    Serial.println("Pengiriman paket data gagal.");
    return;
  }
  Serial.printf("TX#%lu sat%u\n", static_cast<unsigned long>(sequence), packet.satellites);
  digitalWrite(LED_BUILTIN, !digitalRead(LED_BUILTIN));
  if (sequence % DISPLAY_UPDATE_EVERY_N == 0) {
    updateTrackerDisplay(packet);
  }
  delay(LORA_MIN_SEND_GAP_MS);
}

}  // namespace

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, LOW);
  Serial.begin(115200);
  delay(1000);

  char nodeLabel[24];
  formatNodeLabel(NODE_ID, nodeLabel, sizeof(nodeLabel));
  Serial.printf("\n=== %s [ID %d] (mode ringkas): GPS + LoRa ===\n", nodeLabel, NODE_ID);
  gpsSerial.begin(GPS_BAUD_RATE, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);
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

  transmitGpsData();
}
