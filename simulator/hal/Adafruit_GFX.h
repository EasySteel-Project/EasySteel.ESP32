#pragma once

#include "Arduino.h"
#include <cstdarg>
#include <cstddef>
#include <cstdint>

class Adafruit_GFX
{
public:
  Adafruit_GFX(int16_t width, int16_t height);
  virtual ~Adafruit_GFX() = default;

  virtual void drawPixel(int16_t x, int16_t y, uint16_t color) = 0;

  void drawLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t color);
  void drawFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color);
  void drawFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color);
  void drawRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color);
  void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color);
  void drawRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, uint16_t color);
  void drawCircle(int16_t x0, int16_t y0, int16_t r, uint16_t color);
  void fillCircle(int16_t x0, int16_t y0, int16_t r, uint16_t color);
  void drawBitmap(int16_t x, int16_t y, const uint8_t* bitmap, int16_t w, int16_t h, uint16_t color);

  void setCursor(int16_t x, int16_t y);
  void setTextSize(uint8_t size);
  void setTextColor(uint16_t color);
  void setTextColor(uint16_t color, uint16_t background);
  void setTextWrap(bool wrap);

  size_t write(uint8_t character);
  size_t print(const char* text);
  size_t print(const String& text);
  size_t print(char character);
  size_t print(int value);
  size_t print(unsigned int value);
  size_t print(long value);
  size_t print(unsigned long value);
  size_t println(const char* text = "");
  size_t println(const String& text);
  size_t printf(const char* format, ...);

  int16_t width() const { return width_; }
  int16_t height() const { return height_; }

protected:
  void drawCircleHelper(int16_t x0, int16_t y0, int16_t r, uint8_t cornerName, uint16_t color);
  void fillCircleHelper(int16_t x0, int16_t y0, int16_t r, uint8_t corners, int16_t delta, uint16_t color);
  void drawChar(int16_t x, int16_t y, unsigned char character, uint16_t color, uint16_t background, uint8_t size);

  int16_t width_;
  int16_t height_;
  int16_t cursorX_ = 0;
  int16_t cursorY_ = 0;
  uint16_t textColor_ = 1;
  uint16_t textBgColor_ = 1;
  uint8_t textSize_ = 1;
  bool textWrap_ = true;
};
