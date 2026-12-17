#pragma once

#include "Adafruit_GFX.h"
#include "Wire.h"
#include <array>
#include <cstdint>

constexpr uint16_t SH110X_BLACK = 0;
constexpr uint16_t SH110X_WHITE = 1;
constexpr uint16_t SH110X_INVERSE = 2;

class Adafruit_SH1106G : public Adafruit_GFX
{
public:
  static constexpr int16_t DISPLAY_WIDTH = 128;
  static constexpr int16_t DISPLAY_HEIGHT = 64;
  static constexpr size_t FRAMEBUFFER_BYTES = (DISPLAY_WIDTH * DISPLAY_HEIGHT) / 8;

  Adafruit_SH1106G(int16_t width, int16_t height, TwoWire* wire, int8_t resetPin = -1);

  bool begin(uint8_t i2cAddress = 0x3C, bool reset = true);
  void clearDisplay();
  void display();
  void setContrast(uint8_t contrast);
  void drawPixel(int16_t x, int16_t y, uint16_t color) override;

private:
  std::array<uint8_t, FRAMEBUFFER_BYTES> buffer_ = {};
  uint8_t contrast_ = 0xFF;
};
