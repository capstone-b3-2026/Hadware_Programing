#pragma once
#include <Wire.h>
constexpr int SSD1306_SWITCHCAPVCC = 0, SSD1306_WHITE = 1;
class Adafruit_SSD1306 {
 public:
  Adafruit_SSD1306(int, int, TwoWire *, int) {}
  bool begin(int, int) { return true; }
  void setTextSize(int) {}
  void setTextColor(int) {}
  void clearDisplay() {}
  void setCursor(int, int) {}
  template<class... Args> void printf(const char *, Args...) {}
  void println(const char *) {}
  void display() {}
};
