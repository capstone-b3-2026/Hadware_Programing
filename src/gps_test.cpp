// Uji GPS saja (tanpa LoRa/OLED): tampilkan data mentah NMEA dari modul GPS dan
// ringkasan status tiap 2 detik beserta diagnosis kalau bermasalah. Pin dan baud
// diambil dari config.h, sama persis dengan firmware pendaki. Sambungan lengkap:
// TX GPS -> RX ESP32, RX GPS <- TX ESP32. Pemindaian awal tetap RX-only;
// TX ESP32 baru aktif setelah wiring utama terkonfirmasi dari NMEA valid.
// Buka Serial Monitor 115200 baud.

#include <Arduino.h>
#include <TinyGPSPlus.h>

#include "config.h"

namespace {

constexpr uint32_t STATUS_EVERY_MS = 2000;
constexpr uint32_t DROPOUT_MS = 2500;

TinyGPSPlus gps;
HardwareSerial gpsSerial(2);

uint32_t totalBytes = 0;
uint32_t bytesAtLastStatus = 0;
uint32_t lastByteMs = 0;
uint32_t lastStatusMs = 0;
uint32_t dropouts = 0;
bool hadData = false;
bool inDropout = false;

const char *diagnose() {
  if (totalBytes == 0) {
    return "TIDAK ADA DATA. Cek: TX modul GPS -> pin RX ESP32 (GPS_RX_PIN), GND GPS ke GND ESP32, VCC stabil.";
  }
  if (inDropout) {
    return "DATA BERHENTI. Modul GPS kemungkinan reset: kontak VCC/GND kendor atau daya tidak stabil.";
  }
  if (gps.passedChecksum() == 0) {
    return "Ada byte, belum ada kalimat NMEA valid. Cek baud, output NMEA, kabel, atau daya.";
  }
  if (!gps.location.isValid()) {
    return "GPS hidup, belum dapat posisi. Bawa ke luar ruangan dan tunggu (cold start bisa beberapa menit).";
  }
  if (gps.location.age() > GPS_MAX_FIX_AGE_MS) {
    return "Data UART masuk, tetapi posisi sudah basi. Cek antena dan pandangan langit.";
  }
  return "FIX OK.";
}

void printStatus(uint32_t now) {
  const uint32_t received = totalBytes - bytesAtLastStatus;
  bytesAtLastStatus = totalBytes;

  Serial.printf("\n[status] byte=%lu (+%lu) | kalimat valid=%lu gagal=%lu | putus=%lu | sat=",
                static_cast<unsigned long>(totalBytes), static_cast<unsigned long>(received),
                static_cast<unsigned long>(gps.passedChecksum()),
                static_cast<unsigned long>(gps.failedChecksum()),
                static_cast<unsigned long>(dropouts));
  if (gps.satellites.isValid()) {
    Serial.printf("%lu", static_cast<unsigned long>(gps.satellites.value()));
  } else {
    Serial.print("-");
  }
  if (gps.hdop.isValid()) {
    Serial.printf(" | HDOP=%.2f", gps.hdop.hdop());
  }
  if (gps.location.isValid()) {
    Serial.printf(" | LAT=%.7f LON=%.7f (umur %lu ms)", gps.location.lat(), gps.location.lng(),
                  static_cast<unsigned long>(gps.location.age()));
  } else {
    Serial.print(" | LAT=- LON=- (menunggu fix)");
  }
  Serial.printf("\n[diagnosis] %s\n", diagnose());
  (void)now;
}

}  // namespace

// Ukur keadaan listrik sebuah pin TANPA UART: dengan pull-down/pull-up internal
// indikasi level/pull dan aktivitas selama ~2 dtk. Aktivitas pin belum membuktikan
// NMEA valid dan tidak dapat memastikan jalur kabel hanya dari dua sampel level.
void probePin(int pin, const char *name) {
  pinMode(pin, INPUT_PULLDOWN);
  delay(5);
  const int withPulldown = digitalRead(pin);
  pinMode(pin, INPUT_PULLUP);
  delay(5);
  const int withPullup = digitalRead(pin);

  uint32_t edges = 0;
  int last = withPullup;
  const uint32_t start = millis();
  while (millis() - start < 2000) {
    const int v = digitalRead(pin);
    if (v != last) {
      edges++;
      last = v;
    }
    delayMicroseconds(50);
  }

  const char *state = "?";
  if (withPulldown == 1 && withPullup == 1) state = "DIDORONG HIGH (ada perangkat aktif, idle)";
  else if (withPulldown == 0 && withPullup == 0) state = "DIDORONG LOW (ke GND / perangkat mati)";
  else if (withPulldown == 0 && withPullup == 1) state = "MENGAMBANG (tidak tersambung ke apa pun)";
  Serial.printf("  %s (GPIO%d): indikasi %s | perubahan sinyal 2 dtk: %lu%s\n", name, pin, state,
                static_cast<unsigned long>(edges), edges > 20 ? "  <-- ADA AKTIVITAS, cek NMEA" : "");
  pinMode(pin, INPUT);
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\n--- UJI PIN (tanpa UART) ---");
  probePin(GPS_RX_PIN, "pin RX ESP32, harusnya dari TX GPS");
  probePin(GPS_TX_PIN, "pin TX ESP32, diperiksa sebagai input saat startup");
  Serial.printf("\n=== UJI GPS: RX utama=%d, TX=%d, baud %d ===\n",
                GPS_RX_PIN, GPS_TX_PIN, GPS_BAUD_RATE);
  Serial.printf("Wiring: TX GPS -> GPIO%d; RX GPS <- GPIO%d; GND bersama; VCC sesuai diagram.\n",
                GPS_RX_PIN, GPS_TX_PIN);
  Serial.println("Saat pemindaian, TX ESP32 nonaktif. Koordinat diterima melalui TX GPS -> RX ESP32.");
  gpsSerial.setRxBufferSize(1024);

  // Coba kedua kemungkinan pemasangan kabel: TX GPS di GPS_RX_PIN (benar) atau di
  // GPS_TX_PIN (tertukar), lalu prioritaskan kalimat dengan checksum valid.
  const int candidates[2] = {GPS_RX_PIN, GPS_TX_PIN};
  uint32_t got[2] = {0, 0};
  uint32_t valid[2] = {0, 0};
  Serial.println("--- COBA BACA UART DI KEDUA PIN ---");
  for (int i = 0; i < 2; ++i) {
    TinyGPSPlus probe;
    gpsSerial.begin(GPS_BAUD_RATE, SERIAL_8N1, candidates[i], -1);
    const uint32_t start = millis();
    while (millis() - start < 3000) {
      while (gpsSerial.available()) {
        probe.encode(static_cast<char>(gpsSerial.read()));
        got[i]++;
      }
      delay(1);
    }
    valid[i] = probe.passedChecksum();
    gpsSerial.end();
    Serial.printf("  RX di GPIO%d: %lu byte, %lu kalimat NMEA valid dalam 3 dtk\n", candidates[i],
                  static_cast<unsigned long>(got[i]), static_cast<unsigned long>(valid[i]));
  }
  // Prioritaskan checksum valid. Jika keduanya belum valid, gunakan RX sesuai
  // konfigurasi supaya noise pada pin alternatif tidak dianggap GPS terdeteksi.
  const int rxPin = valid[1] > valid[0] ? candidates[1] : candidates[0];
  if (got[0] == 0 && got[1] == 0) {
    Serial.println("  Kedua pin tidak menerima byte apa pun.");
  } else if (valid[0] == 0 && valid[1] == 0) {
    Serial.println("  Ada byte, tetapi NMEA belum terkonfirmasi; lanjut pada RX utama config.h.");
  } else if (rxPin != GPS_RX_PIN) {
    Serial.printf("  >>> KABEL TERTUKAR: TX GPS ada di GPIO%d, bukan GPIO%d (sesuai config.h).\n",
                  rxPin, GPS_RX_PIN);
  } else {
    Serial.println("  Kabel benar: TX GPS di pin yang sesuai config.h.");
  }
  // Jangan menggerakkan GPIO17 jika TX GPS mungkin salah terpasang ke sana.
  // RX GPS boleh tetap terhubung selama pemindaian karena kedua pin ESP input.
  const bool wiringConfirmed = valid[0] > 0 && got[1] == 0;
  const int txPin = wiringConfirmed ? GPS_TX_PIN : -1;
  gpsSerial.begin(GPS_BAUD_RATE, SERIAL_8N1, rxPin, txPin);
  if (wiringConfirmed) {
    Serial.printf("UART dua arah aktif: RX ESP32=GPIO%d, TX ESP32=GPIO%d.\n",
                  rxPin, txPin);
  } else {
    Serial.println("TX ESP32 belum diaktifkan karena wiring utama belum terkonfirmasi. Mode terima tetap berjalan.");
    Serial.println("Periksa daya dan kabel, lalu RESET untuk mengulang pemeriksaan sebelum UART dua arah aktif.");
  }
  Serial.println("Program menampilkan NMEA dan LAT/LON; tidak mengirim perintah konfigurasi GPS.");
}

void loop() {
  while (gpsSerial.available()) {
    const char c = static_cast<char>(gpsSerial.read());
    totalBytes++;
    lastByteMs = millis();
    hadData = true;
    inDropout = false;
    gps.encode(c);
    Serial.write(c);
  }

  const uint32_t now = millis();
  if (hadData && !inDropout && now - lastByteMs > DROPOUT_MS) {
    inDropout = true;
    dropouts++;
    Serial.println("\n[!] Data GPS berhenti mengalir.");
  }
  if (now - lastStatusMs >= STATUS_EVERY_MS) {
    lastStatusMs = now;
    printStatus(now);
  }
}
