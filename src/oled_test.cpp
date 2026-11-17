// Uji OLED SSD1306 I2C saja: SDA26, SCL14 pada deretan yang sama dengan D34.
// Pin tes terpisah dari pin OLED firmware portable di config.h.
#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "config.h"

namespace {
constexpr uint8_t TEST_SDA_PIN = 26;
constexpr uint8_t TEST_SCL_PIN = 14;
Adafruit_SSD1306 display(OLED_SCREEN_WIDTH, OLED_SCREEN_HEIGHT, &Wire, -1,
                        100000UL, 100000UL);
bool displayReady = false;
uint8_t oledAddress = OLED_I2C_ADDRESS;

bool detected(uint8_t address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}
}  // namespace

void setup() {
  Serial.begin(115200);
  delay(300);
  Wire.begin(TEST_SDA_PIN, TEST_SCL_PIN, 100000);
  Wire.setTimeOut(25);
  Serial.printf("TES OLED SSD1306 %dx%d | SDA=%d SCL=%d\n",
                OLED_SCREEN_WIDTH, OLED_SCREEN_HEIGHT, TEST_SDA_PIN, TEST_SCL_PIN);

  if (!detected(oledAddress)) {
    oledAddress = (OLED_I2C_ADDRESS == 0x3C) ? 0x3D : 0x3C;
    if (!detected(oledAddress)) {
      Serial.println("OLED tidak terdeteksi di 0x3C/0x3D.");
      Serial.printf("Cek VCC=3V3, GND, SDA=D%u, SCL=D%u; lalu tekan EN/RESET.\n",
                    TEST_SDA_PIN, TEST_SCL_PIN);
      return;
    }
  }
  Serial.printf("Perangkat I2C terdeteksi: 0x%02X\n", oledAddress);
  // Wire sudah diinisialisasi dengan pin tes; jangan mulai ulang bus.
  if (!display.begin(SSD1306_SWITCHCAPVCC, oledAddress, false, false)) {
    Serial.println("Gagal mengalokasikan framebuffer OLED.");
    return;
  }
  displayReady = true;
  display.setTextColor(SSD1306_WHITE);
  display.setTextWrap(false);
  Serial.println("Cek layar: TES OLED, penghitung detik, dan batang bergerak.");
  Serial.println("ACK I2C saja belum membuktikan controller/layar berfungsi.");
}

void loop() {
  if (!displayReady) {
    delay(1000);
    return;
  }
  const uint32_t seconds = millis() / 1000;
  display.clearDisplay();
  display.setTextSize(2);
  display.setCursor(8, 4);
  display.print("TES OLED");
  display.setTextSize(1);
  display.setCursor(8, 25);
  display.printf("ESP32 | I2C 0x%02X", oledAddress);
  display.setCursor(8, 37);
  display.printf("Waktu: %lu detik", static_cast<unsigned long>(seconds));
  display.drawRect(7, 51, 114, 9, SSD1306_WHITE);
  display.fillRect(9, 53, (seconds % 11) * 10, 5, SSD1306_WHITE);
  display.display();
  Serial.printf("OLED tick: %lu detik\n", static_cast<unsigned long>(seconds));
  delay(1000);
}
