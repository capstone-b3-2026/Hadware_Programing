#pragma once
// Shared real tracker app; entry points select ADC/unwired or INA219 battery.
#include <Arduino.h>
#include <TinyGPSPlus.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <esp_system.h>
#include <math.h>
#include "real_radio.h"
#include "real_test_route.h"
#if defined(REAL_USE_INA219)
#include "ina219_battery.h"
#endif

using namespace RealProtocol;
using namespace RealFirmware;
namespace {
constexpr int LED_PIN = 2;
Radio radio;
HardwareSerial gpsSerial(2);
TinyGPSPlus gps;
Adafruit_SSD1306 display(OLED_SCREEN_WIDTH, OLED_SCREEN_HEIGHT, &Wire, -1);
bool displayReady = false;
uint32_t bootId = 0, sequence = 0, nextGpsAt = 0, nextInitAt = 0;
uint32_t nextDisplayAt = 0, nextBatteryAt = 0, nextStatsAt = 0;
uint8_t batteryPct = UNKNOWN_BATTERY;
SosState sos;
#if defined(REAL_USE_INA219)
RealBattery::Monitor batteryMonitor(Wire);
#endif
#ifdef PORTABLE_TEST_LOG
uint32_t sosPressAt = 0;
bool sosPressKnown = false;
#endif

void feedGps() {
  int budget = 512;
  while (budget-- && gpsSerial.available()) gps.encode(static_cast<char>(gpsSerial.read()));
}
uint16_t clamp16(double value) {
  return value <= 0 ? 0 : value >= 65535 ? 65535 : static_cast<uint16_t>(lround(value));
}
Packet snapshot(Type type, uint32_t now) {
  Packet p = makePacket(type, NODE_ID, bootId);
  p.sequence = sequence; p.trackerUptimeMs = now;
  p.eventId = sos.event; p.attempt = sos.attempt;
  p.sos = sos.active; p.batteryPct = batteryPct;
  if (gps.location.isValid() && gps.location.age() <= GPS_MAX_FIX_AGE_MS) {
    p.gpsFlags |= LocationValid;
    p.latitudeE7 = static_cast<int32_t>(lround(gps.location.lat() * 1e7));
    p.longitudeE7 = static_cast<int32_t>(lround(gps.location.lng() * 1e7));
    p.gpsAgeMs = gps.location.age();
  }
  if (gps.altitude.isValid() && gps.altitude.age() <= GPS_MAX_FIX_AGE_MS) {
    p.gpsFlags |= AltitudeValid; p.altitudeCm = lround(gps.altitude.meters() * 100);
  }
  if (gps.speed.isValid() && gps.speed.age() <= GPS_MAX_FIX_AGE_MS) {
    p.gpsFlags |= SpeedValid; p.speedCentiKph = clamp16(gps.speed.kmph() * 100);
  }
  if (gps.date.isValid() && gps.date.age() <= GPS_MAX_FIX_AGE_MS && gps.date.year() >= 2024) {
    p.gpsFlags |= DateValid; p.year = gps.date.year();
    p.month = gps.date.month(); p.day = gps.date.day();
  }
  if (gps.time.isValid() && gps.time.age() <= GPS_MAX_FIX_AGE_MS) {
    p.gpsFlags |= TimeValid; p.hour = gps.time.hour();
    p.minute = gps.time.minute(); p.second = gps.time.second();
  }
  if (gps.satellites.isValid() && gps.satellites.age() <= GPS_MAX_FIX_AGE_MS)
    p.satellites = gps.satellites.value() > 255 ? 255 : gps.satellites.value();
  if (gps.hdop.isValid() && gps.hdop.age() <= GPS_MAX_FIX_AGE_MS)
    p.hdopCenti = clamp16(gps.hdop.value());
  seal(p); return p;
}
void changeSos(bool active, uint32_t now) {
  if (!sos.change(active, now)) return;
  Preferences storage;
  bool saved = storage.begin("real_tracker", false);
  if (saved) {
    saved = storage.putBool("sos_active", active) == 1;
    storage.end();
  }
  if (!saved) Serial.println("SOS_STORAGE_FAIL: radio event still queued, reboot persistence unavailable");
  Serial.printf("SOS_%s event=%lu; waiting for BASE receipt\n", active ? "ACTIVE" : "CLEAR",
                static_cast<unsigned long>(sos.event));
}
void pollButton(uint32_t now) {
  (void)now;  // button and bench controls may both be unconfigured
#if REAL_SOS_BUTTON_PIN >= 0
  // Active-low to GND. GPIO34..39 require an EXTERNAL pull-up.
  static SosButton button;
  const bool raw = digitalRead(REAL_SOS_BUTTON_PIN) == LOW;
#ifdef PORTABLE_TEST_LOG
  const bool wasPressed = button.pressed();
#endif
  int action = button.poll(raw, sos.active, now, REAL_SOS_DEBOUNCE_MS,
                           REAL_SOS_PRESS_MS, REAL_SOS_CLEAR_PRESS_MS);
#ifdef PORTABLE_TEST_LOG
  if (button.pressed() != wasPressed) {
    const bool pressed = button.pressed();
    batteryMonitor.noteSos(pressed ? "SOS_PRESS" : "SOS_RELEASE",
        pressed ? button.rawPressAt() : now, sos.active, 0, 0, true, button.rawPressAt());
  }
  if (action) {
    const uint32_t oldId = sos.event;
    changeSos(action > 0, now);
    if (sos.event != oldId) {
      sosPressKnown = true;
      sosPressAt = button.rawPressAt();
      batteryMonitor.noteSos(sos.active ? "SOS_ACTIVE" : "SOS_CLEAR", now,
          sos.active, sos.event, 0, true, sosPressAt);
    }
  }
#else
  if (action) changeSos(action > 0, now);
#endif
#endif
#if REAL_BENCH_SOS_COMMANDS
  // Explicit opt-in BENCH ONLY: '!' activate; '~' local clear. Never base ACK.
  for (int budget = 16; budget-- && Serial.available();) {
    int c = Serial.read();
    if (c == '!') changeSos(true, now);
    else if (c == '~') changeSos(false, now);
  }
#endif
}
void updateBattery(uint32_t now) {
#if defined(REAL_USE_INA219)
  batteryMonitor.poll(now);
  batteryPct = batteryMonitor.percent(now);
#else
  if (!due(now, nextBatteryAt)) return;
  nextBatteryAt = now + 5000;
#if REAL_BATTERY_ADC_PIN >= 0
  uint32_t sum = 0;
  for (int i = 0; i < 8; ++i) sum += analogReadMilliVolts(REAL_BATTERY_ADC_PIN);
  const float mv = sum / 8.0f * REAL_BATTERY_DIVIDER_RATIO;
  // Initial 1S Li-ion VOLTAGE estimate only, not a coulomb-counted fuel gauge.
  batteryPct = mv < 2500 || mv > 4400 ? UNKNOWN_BATTERY :
      static_cast<uint8_t>(constrain((mv - 3300) / 9.0f, 0.0f, 100.0f));
#endif
#endif
}
void updateDisplay(uint32_t now) {
  if (!displayReady || !due(now, nextDisplayAt)) return;
  nextDisplayAt = now + 1000;
  display.clearDisplay(); display.setCursor(0, 0);
  display.printf("H%02d GPS #%lu\n", NODE_ID, static_cast<unsigned long>(sequence));
  if (gps.location.isValid() && gps.location.age() <= GPS_MAX_FIX_AGE_MS)
    display.printf("%.5f %.5f\n", gps.location.lat(), gps.location.lng());
  else display.println("GPS: belum fix/basi");
  display.println(radio.ready ? "GPS: satu arah" : "Radio belum siap");
  if (sos.pending) display.println(sos.active ? "SOS: MENUNGGU BASE" : "CLEAR: tunggu base");
  else if (sos.confirmed) display.println(sos.active ? "SOS: DITERIMA BASE" : "SOS: dibatalkan");
  else display.println("SOS: siaga");
#if REAL_SOS_BUTTON_PIN < 0
  display.println("Tombol belum diatur");
#endif
  bool batteryLow = batteryPct <= 5;
#if defined(REAL_USE_INA219)
  if (batteryMonitor.state(now) == GaugeState::Ok && batteryMonitor.sensor.millivolts <= 3300)
    batteryLow = true;
#endif
  if (batteryPct <= 100)
    display.printf("Bat ~%u%%%s\n", batteryPct, batteryLow ? " RENDAH" : "");
  else display.println("Baterai: belum dibaca");
#if defined(REAL_USE_INA219)
  if (batteryMonitor.state(now) == GaugeState::Ok)
    display.printf("%.2fV %+.0fmA\n", batteryMonitor.sensor.millivolts / 1000.0,
                   static_cast<double>(batteryMonitor.sensor.currentMa));
#if REAL_BATTERY_FLASH_LOG
  display.printf("LOG %s #%u\n", batteryMonitor.logActive() ? "REC" : "IDLE", batteryMonitor.logId());
#endif
#endif
  display.display();
}
}  // namespace

void setup() {
  Serial.begin(115200); pinMode(LED_PIN, OUTPUT);
  randomSeed(esp_random());
  gpsSerial.setRxBufferSize(2048);
  gpsSerial.begin(GPS_BAUD_RATE, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);
  Wire.begin(OLED_SDA_PIN, OLED_SCL_PIN);
  Wire.setTimeOut(25);
  displayReady = display.begin(SSD1306_SWITCHCAPVCC, OLED_I2C_ADDRESS);
  if (displayReady) { display.setTextSize(1); display.setTextColor(SSD1306_WHITE); }
#if REAL_SOS_BUTTON_PIN >= 0
  pinMode(REAL_SOS_BUTTON_PIN, REAL_SOS_BUTTON_PIN >= 34 ? INPUT : INPUT_PULLUP);
#else
  Serial.println("WARNING SOS button UNCONFIGURED: set REAL_SOS_BUTTON_PIN after wiring");
#endif
  bootId = nextBootId();
#ifdef PORTABLE_TEST_LOG
  batteryMonitor.portable.boot = bootId;
#endif
#if defined(REAL_USE_INA219)
  batteryMonitor.begin(millis(), "PORTABLE");
#elif REAL_BATTERY_ADC_PIN >= 0
  analogSetPinAttenuation(REAL_BATTERY_ADC_PIN, ADC_11db);
#else
  Serial.println("WARNING battery UNCONFIGURED: CSV battery will be '-' (not 0%)");
#endif
  if (!bootId) Serial.println("FATAL boot counter NVS unavailable: radio transmission disabled");
  else {
    Preferences storage;
    if (storage.begin("real_tracker", true)) {
      const bool active = storage.getBool("sos_active", false); storage.end();
      if (active && sos.change(true, millis())) {
#ifdef PORTABLE_TEST_LOG
        batteryMonitor.noteSos("SOS_RESTORED", millis(), true, sos.event);
#endif
      }
    }
  }
  nextGpsAt = millis() + jitter(1000, 3000);
  Serial.printf("REAL_V2 tracker ID=%d boot=%lu. Unique NODE_ID per portable!\n",
                NODE_ID, static_cast<unsigned long>(bootId));
  if (RealTestRoute::REQUIRED_RELAY)
    Serial.printf("TEST_ROUTE_REQUIRED,R%u; direct base ACK ignored\n", RealTestRoute::REQUIRED_RELAY);
}
void loop() {
  uint32_t now = millis();
  feedGps(); pollButton(now); updateBattery(now);
  if (bootId && !radio.ready && due(now, nextInitAt)) {
    radio.begin(); nextInitAt = millis() + 10000;
    if (!radio.ready) Serial.println("RADIO_INIT_FAILED; retry in 10s");
    feedGps();
  }
#ifdef PORTABLE_TEST_LOG
  now = millis();
#endif
  radio.poll(now);
  Packet incoming; int16_t rssi;
  for (int budget = 4; budget-- && radio.decoder.pop(incoming, rssi);) {
    if (!RealTestRoute::acceptsAck(incoming)) continue;
    if (sos.acknowledge(incoming, NODE_ID, bootId)) {
#ifdef PORTABLE_TEST_LOG
      batteryMonitor.noteSos("SOS_ACK", now, sos.active, sos.event,
          sos.attempt, sosPressKnown, sosPressAt);
#endif
      Serial.printf("SOS_BASE_ACK event=%lu attempts=%lu elapsed=%lums (NOT operator ACK)\n",
                    static_cast<unsigned long>(sos.event), static_cast<unsigned long>(sos.attempt),
                    static_cast<unsigned long>(now - sos.firstSentAt));
    }
  }
  if (bootId && sos.pending && due(now, sos.nextAt) && radio.canSend(now)) {
    Packet p = snapshot(Type::Sos, now); p.attempt = sos.attempt + 1;
    if (radio.send(p, now)) {
      const uint32_t retry = sos.attempt < REAL_SOS_FAST_ATTEMPTS ?
          REAL_SOS_RETRY_MS : REAL_SOS_SLOW_RETRY_MS;
      sos.sent(now, retry + jitter(0, 1000));
#ifdef PORTABLE_TEST_LOG
      batteryMonitor.noteSos("SOS_TX", now, sos.active, sos.event,
          sos.attempt, sosPressKnown, sosPressAt);
#endif
      Serial.printf("SOS_TX event=%lu attempt=%lu active=%u\n",
          static_cast<unsigned long>(sos.event), static_cast<unsigned long>(sos.attempt), sos.active);
    }
  } else if (bootId && due(now, nextGpsAt) && radio.canSend(now)) {
    Packet p = snapshot(Type::Gps, now); p.sequence = sequence + 1;
    if (p.sos && !p.attempt) p.attempt = 1;
    if (radio.send(p, now)) {
      ++sequence;
#ifdef PORTABLE_TEST_LOG
      auto &g = batteryMonitor.portable.latest;
      g.available = true;
      g.packet = p;
      g.satsAvailable = gps.satellites.isValid() && gps.satellites.age() <= GPS_MAX_FIX_AGE_MS;
      g.hdopAvailable = gps.hdop.isValid() && gps.hdop.age() <= GPS_MAX_FIX_AGE_MS;
      if (PORTABLE_TEST_EACH_GPS)
        batteryMonitor.portable.push("GPS_TX", now, sos.active);
#endif
      const uint32_t spread = LORA_SEND_INTERVAL_MS * LORA_SEND_JITTER_PERCENT / 100;
      nextGpsAt = now + jitter(LORA_SEND_INTERVAL_MS - spread, LORA_SEND_INTERVAL_MS + spread);
      Serial.printf("GPS_TX seq=%lu valid=%u age=%lu sos=%u (NO ACK)\n",
          static_cast<unsigned long>(sequence), p.gpsFlags,
          static_cast<unsigned long>(p.gpsAgeMs), p.sos);
    }
  }
  digitalWrite(LED_PIN, sos.active && (sos.confirmed || (now / 300) % 2));
  updateDisplay(now);
  if (due(now, nextStatsAt)) {
    nextStatsAt = now + 30000; radioStats(radio);
    Serial.printf("GPS_DIAG chars=%lu passed=%lu failed=%lu\n",
        static_cast<unsigned long>(gps.charsProcessed()),
        static_cast<unsigned long>(gps.passedChecksum()), static_cast<unsigned long>(gps.failedChecksum()));
  }
  delay(1);
}
