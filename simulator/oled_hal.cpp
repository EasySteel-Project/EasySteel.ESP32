#include "Adafruit_SH110X.h"
#include "host.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

TwoWire Wire;

namespace
{
// Classic 5x7 bitmap font for printable ASCII (0x20..0x7E), matching Adafruit_GFX metrics.
// Each glyph is 5 vertical columns; bit 0 is the top row, bit 7 is the bottom row.
constexpr uint8_t FONT_5X7[95 * 5] = {
  0x00, 0x00, 0x00, 0x00, 0x00, // ' ' (0x20)
  0x00, 0x00, 0x5F, 0x00, 0x00, // '!'
  0x00, 0x07, 0x00, 0x07, 0x00, // '"'
  0x14, 0x7F, 0x14, 0x7F, 0x14, // '#'
  0x24, 0x2A, 0x7F, 0x2A, 0x12, // '$'
  0x23, 0x13, 0x08, 0x64, 0x62, // '%'
  0x36, 0x49, 0x56, 0x20, 0x50, // '&'
  0x00, 0x08, 0x07, 0x03, 0x00, // '''
  0x00, 0x1C, 0x22, 0x41, 0x00, // '('
  0x00, 0x41, 0x22, 0x1C, 0x00, // ')'
  0x2A, 0x1C, 0x7F, 0x1C, 0x2A, // '*'
  0x08, 0x08, 0x3E, 0x08, 0x08, // '+'
  0x00, 0x80, 0x70, 0x30, 0x00, // ','
  0x08, 0x08, 0x08, 0x08, 0x08, // '-'
  0x00, 0x00, 0x60, 0x60, 0x00, // '.'
  0x20, 0x10, 0x08, 0x04, 0x02, // '/'
  0x3E, 0x51, 0x49, 0x45, 0x3E, // '0'
  0x00, 0x42, 0x7F, 0x40, 0x00, // '1'
  0x72, 0x49, 0x49, 0x49, 0x46, // '2'
  0x21, 0x41, 0x49, 0x4D, 0x33, // '3'
  0x18, 0x14, 0x12, 0x7F, 0x10, // '4'
  0x27, 0x45, 0x45, 0x45, 0x39, // '5'
  0x3C, 0x4A, 0x49, 0x49, 0x31, // '6'
  0x41, 0x21, 0x11, 0x09, 0x07, // '7'
  0x36, 0x49, 0x49, 0x49, 0x36, // '8'
  0x46, 0x49, 0x49, 0x29, 0x1E, // '9'
  0x00, 0x00, 0x14, 0x00, 0x00, // ':'
  0x00, 0x40, 0x34, 0x00, 0x00, // ';'
  0x00, 0x08, 0x14, 0x22, 0x41, // '<'
  0x14, 0x14, 0x14, 0x14, 0x14, // '='
  0x00, 0x41, 0x22, 0x14, 0x08, // '>'
  0x02, 0x01, 0x59, 0x09, 0x06, // '?'
  0x3E, 0x41, 0x5D, 0x59, 0x4E, // '@'
  0x7C, 0x12, 0x11, 0x12, 0x7C, // 'A'
  0x7F, 0x49, 0x49, 0x49, 0x36, // 'B'
  0x3E, 0x41, 0x41, 0x41, 0x22, // 'C'
  0x7F, 0x41, 0x41, 0x41, 0x3E, // 'D'
  0x7F, 0x49, 0x49, 0x49, 0x41, // 'E'
  0x7F, 0x09, 0x09, 0x09, 0x01, // 'F'
  0x3E, 0x41, 0x41, 0x51, 0x73, // 'G'
  0x7F, 0x08, 0x08, 0x08, 0x7F, // 'H'
  0x00, 0x41, 0x7F, 0x41, 0x00, // 'I'
  0x20, 0x40, 0x41, 0x3F, 0x01, // 'J'
  0x7F, 0x08, 0x14, 0x22, 0x41, // 'K'
  0x7F, 0x40, 0x40, 0x40, 0x40, // 'L'
  0x7F, 0x02, 0x1C, 0x02, 0x7F, // 'M'
  0x7F, 0x04, 0x08, 0x10, 0x7F, // 'N'
  0x3E, 0x41, 0x41, 0x41, 0x3E, // 'O'
  0x7F, 0x09, 0x09, 0x09, 0x06, // 'P'
  0x3E, 0x41, 0x51, 0x21, 0x5E, // 'Q'
  0x7F, 0x09, 0x19, 0x29, 0x46, // 'R'
  0x26, 0x49, 0x49, 0x49, 0x32, // 'S'
  0x03, 0x01, 0x7F, 0x01, 0x03, // 'T'
  0x3F, 0x40, 0x40, 0x40, 0x3F, // 'U'
  0x1F, 0x20, 0x40, 0x20, 0x1F, // 'V'
  0x3F, 0x40, 0x38, 0x40, 0x3F, // 'W'
  0x63, 0x14, 0x08, 0x14, 0x63, // 'X'
  0x03, 0x04, 0x78, 0x04, 0x03, // 'Y'
  0x61, 0x59, 0x49, 0x4D, 0x43, // 'Z'
  0x00, 0x7F, 0x41, 0x41, 0x41, // '['
  0x02, 0x04, 0x08, 0x10, 0x20, // '\'
  0x00, 0x41, 0x41, 0x41, 0x7F, // ']'
  0x04, 0x02, 0x01, 0x02, 0x04, // '^'
  0x40, 0x40, 0x40, 0x40, 0x40, // '_'
  0x00, 0x03, 0x07, 0x08, 0x00, // '`'
  0x20, 0x54, 0x54, 0x78, 0x40, // 'a'
  0x7F, 0x28, 0x44, 0x44, 0x38, // 'b'
  0x38, 0x44, 0x44, 0x44, 0x28, // 'c'
  0x38, 0x44, 0x44, 0x28, 0x7F, // 'd'
  0x38, 0x54, 0x54, 0x54, 0x18, // 'e'
  0x00, 0x08, 0x7E, 0x09, 0x02, // 'f'
  0x18, 0xA4, 0xA4, 0x9C, 0x78, // 'g'
  0x7F, 0x08, 0x04, 0x04, 0x78, // 'h'
  0x00, 0x44, 0x7D, 0x40, 0x00, // 'i'
  0x20, 0x40, 0x40, 0x3D, 0x00, // 'j'
  0x7F, 0x10, 0x28, 0x44, 0x00, // 'k'
  0x00, 0x41, 0x7F, 0x40, 0x00, // 'l'
  0x7C, 0x04, 0x78, 0x04, 0x78, // 'm'
  0x7C, 0x08, 0x04, 0x04, 0x78, // 'n'
  0x38, 0x44, 0x44, 0x44, 0x38, // 'o'
  0xFC, 0x18, 0x24, 0x24, 0x18, // 'p'
  0x18, 0x24, 0x24, 0x18, 0xFC, // 'q'
  0x7C, 0x08, 0x04, 0x04, 0x08, // 'r'
  0x48, 0x54, 0x54, 0x54, 0x24, // 's'
  0x04, 0x04, 0x3F, 0x44, 0x24, // 't'
  0x3C, 0x40, 0x40, 0x20, 0x7C, // 'u'
  0x1C, 0x20, 0x40, 0x20, 0x1C, // 'v'
  0x3C, 0x40, 0x30, 0x40, 0x3C, // 'w'
  0x44, 0x28, 0x10, 0x28, 0x44, // 'x'
  0x4C, 0x90, 0x90, 0x90, 0x7C, // 'y'
  0x44, 0x64, 0x54, 0x4C, 0x44, // 'z'
  0x00, 0x08, 0x36, 0x41, 0x00, // '{'
  0x00, 0x00, 0x77, 0x00, 0x00, // '|'
  0x00, 0x41, 0x36, 0x08, 0x00, // '}'
  0x02, 0x01, 0x02, 0x04, 0x02  // '~'
};
} // namespace

Adafruit_GFX::Adafruit_GFX(int16_t width, int16_t height)
  : width_(width), height_(height)
{
}

void Adafruit_GFX::drawLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t color)
{
  const bool steep = std::abs(y1 - y0) > std::abs(x1 - x0);
  if (steep)
  {
    std::swap(x0, y0);
    std::swap(x1, y1);
  }
  if (x0 > x1)
  {
    std::swap(x0, x1);
    std::swap(y0, y1);
  }

  const int16_t dx = x1 - x0;
  const int16_t dy = static_cast<int16_t>(std::abs(y1 - y0));
  int16_t err = dx / 2;
  const int16_t yStep = (y0 < y1) ? 1 : -1;

  for (; x0 <= x1; ++x0)
  {
    if (steep)
    {
      drawPixel(y0, x0, color);
    }
    else
    {
      drawPixel(x0, y0, color);
    }
    err -= dy;
    if (err < 0)
    {
      y0 += yStep;
      err += dx;
    }
  }
}

void Adafruit_GFX::drawFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color)
{
  for (int16_t row = 0; row < h; ++row)
  {
    drawPixel(x, static_cast<int16_t>(y + row), color);
  }
}

void Adafruit_GFX::drawFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color)
{
  for (int16_t col = 0; col < w; ++col)
  {
    drawPixel(static_cast<int16_t>(x + col), y, color);
  }
}

void Adafruit_GFX::drawRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color)
{
  if (w <= 0 || h <= 0)
  {
    return;
  }
  drawFastHLine(x, y, w, color);
  drawFastHLine(x, static_cast<int16_t>(y + h - 1), w, color);
  drawFastVLine(x, y, h, color);
  drawFastVLine(static_cast<int16_t>(x + w - 1), y, h, color);
}

void Adafruit_GFX::fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color)
{
  for (int16_t col = x; col < x + w; ++col)
  {
    drawFastVLine(col, y, h, color);
  }
}

void Adafruit_GFX::drawCircleHelper(int16_t x0, int16_t y0, int16_t r, uint8_t cornerName, uint16_t color)
{
  int16_t f = 1 - r;
  int16_t ddFX = 1;
  int16_t ddFY = -2 * r;
  int16_t x = 0;
  int16_t y = r;

  while (x < y)
  {
    if (f >= 0)
    {
      --y;
      ddFY += 2;
      f += ddFY;
    }
    ++x;
    ddFX += 2;
    f += ddFX;
    if (cornerName & 0x4)
    {
      drawPixel(static_cast<int16_t>(x0 + x), static_cast<int16_t>(y0 + y), color);
      drawPixel(static_cast<int16_t>(x0 + y), static_cast<int16_t>(y0 + x), color);
    }
    if (cornerName & 0x2)
    {
      drawPixel(static_cast<int16_t>(x0 + x), static_cast<int16_t>(y0 - y), color);
      drawPixel(static_cast<int16_t>(x0 + y), static_cast<int16_t>(y0 - x), color);
    }
    if (cornerName & 0x8)
    {
      drawPixel(static_cast<int16_t>(x0 - y), static_cast<int16_t>(y0 + x), color);
      drawPixel(static_cast<int16_t>(x0 - x), static_cast<int16_t>(y0 + y), color);
    }
    if (cornerName & 0x1)
    {
      drawPixel(static_cast<int16_t>(x0 - y), static_cast<int16_t>(y0 - x), color);
      drawPixel(static_cast<int16_t>(x0 - x), static_cast<int16_t>(y0 - y), color);
    }
  }
}

void Adafruit_GFX::drawRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, uint16_t color)
{
  if (w <= 0 || h <= 0)
  {
    return;
  }
  const int16_t maxRadius = ((w < h) ? w : h) / 2;
  if (r > maxRadius)
  {
    r = maxRadius;
  }
  drawFastHLine(static_cast<int16_t>(x + r), y, static_cast<int16_t>(w - 2 * r), color);
  drawFastHLine(static_cast<int16_t>(x + r), static_cast<int16_t>(y + h - 1), static_cast<int16_t>(w - 2 * r), color);
  drawFastVLine(x, static_cast<int16_t>(y + r), static_cast<int16_t>(h - 2 * r), color);
  drawFastVLine(static_cast<int16_t>(x + w - 1), static_cast<int16_t>(y + r), static_cast<int16_t>(h - 2 * r), color);

  drawCircleHelper(static_cast<int16_t>(x + r), static_cast<int16_t>(y + r), r, 1, color);
  drawCircleHelper(static_cast<int16_t>(x + w - r - 1), static_cast<int16_t>(y + r), r, 2, color);
  drawCircleHelper(static_cast<int16_t>(x + w - r - 1), static_cast<int16_t>(y + h - r - 1), r, 4, color);
  drawCircleHelper(static_cast<int16_t>(x + r), static_cast<int16_t>(y + h - r - 1), r, 8, color);
}

void Adafruit_GFX::drawCircle(int16_t x0, int16_t y0, int16_t r, uint16_t color)
{
  int16_t f = 1 - r;
  int16_t ddFX = 1;
  int16_t ddFY = -2 * r;
  int16_t x = 0;
  int16_t y = r;

  drawPixel(x0, static_cast<int16_t>(y0 + r), color);
  drawPixel(x0, static_cast<int16_t>(y0 - r), color);
  drawPixel(static_cast<int16_t>(x0 + r), y0, color);
  drawPixel(static_cast<int16_t>(x0 - r), y0, color);

  while (x < y)
  {
    if (f >= 0)
    {
      --y;
      ddFY += 2;
      f += ddFY;
    }
    ++x;
    ddFX += 2;
    f += ddFX;

    drawPixel(static_cast<int16_t>(x0 + x), static_cast<int16_t>(y0 + y), color);
    drawPixel(static_cast<int16_t>(x0 - x), static_cast<int16_t>(y0 + y), color);
    drawPixel(static_cast<int16_t>(x0 + x), static_cast<int16_t>(y0 - y), color);
    drawPixel(static_cast<int16_t>(x0 - x), static_cast<int16_t>(y0 - y), color);
    drawPixel(static_cast<int16_t>(x0 + y), static_cast<int16_t>(y0 + x), color);
    drawPixel(static_cast<int16_t>(x0 - y), static_cast<int16_t>(y0 + x), color);
    drawPixel(static_cast<int16_t>(x0 + y), static_cast<int16_t>(y0 - x), color);
    drawPixel(static_cast<int16_t>(x0 - y), static_cast<int16_t>(y0 - x), color);
  }
}

void Adafruit_GFX::fillCircleHelper(int16_t x0, int16_t y0, int16_t r, uint8_t corners, int16_t delta, uint16_t color)
{
  int16_t f = 1 - r;
  int16_t ddFX = 1;
  int16_t ddFY = -2 * r;
  int16_t x = 0;
  int16_t y = r;
  int16_t px = x;
  int16_t py = y;

  ++delta;

  while (x < y)
  {
    if (f >= 0)
    {
      --y;
      ddFY += 2;
      f += ddFY;
    }
    ++x;
    ddFX += 2;
    f += ddFX;
    if (x < (y + 1))
    {
      if (corners & 1)
      {
        drawFastVLine(static_cast<int16_t>(x0 + x), static_cast<int16_t>(y0 - y), static_cast<int16_t>(2 * y + delta), color);
      }
      if (corners & 2)
      {
        drawFastVLine(static_cast<int16_t>(x0 - x), static_cast<int16_t>(y0 - y), static_cast<int16_t>(2 * y + delta), color);
      }
    }
    if (y != py)
    {
      if (corners & 1)
      {
        drawFastVLine(static_cast<int16_t>(x0 + py), static_cast<int16_t>(y0 - px), static_cast<int16_t>(2 * px + delta), color);
      }
      if (corners & 2)
      {
        drawFastVLine(static_cast<int16_t>(x0 - py), static_cast<int16_t>(y0 - px), static_cast<int16_t>(2 * px + delta), color);
      }
      py = y;
    }
    px = x;
  }
}

void Adafruit_GFX::fillCircle(int16_t x0, int16_t y0, int16_t r, uint16_t color)
{
  drawFastVLine(x0, static_cast<int16_t>(y0 - r), static_cast<int16_t>(2 * r + 1), color);
  fillCircleHelper(x0, y0, r, 3, 0, color);
}

void Adafruit_GFX::drawBitmap(int16_t x, int16_t y, const uint8_t* bitmap, int16_t w, int16_t h, uint16_t color)
{
  const int rowBytes = (w + 7) / 8;
  for (int16_t row = 0; row < h; ++row)
  {
    for (int16_t column = 0; column < w; ++column)
    {
      const uint8_t packedPixels = bitmap[row * rowBytes + column / 8];
      if ((packedPixels & (0x80u >> (column % 8))) != 0)
      {
        drawPixel(x + column, y + row, color);
      }
    }
  }
}

void Adafruit_GFX::setCursor(int16_t x, int16_t y)
{
  cursorX_ = x;
  cursorY_ = y;
}

void Adafruit_GFX::setTextSize(uint8_t size)
{
  textSize_ = (size > 0) ? size : 1;
}

void Adafruit_GFX::setTextColor(uint16_t color)
{
  textColor_ = color;
  textBgColor_ = color;
}

void Adafruit_GFX::setTextColor(uint16_t color, uint16_t background)
{
  textColor_ = color;
  textBgColor_ = background;
}

void Adafruit_GFX::setTextWrap(bool wrap)
{
  textWrap_ = wrap;
}

void Adafruit_GFX::drawChar(int16_t x, int16_t y, unsigned char character, uint16_t color, uint16_t background, uint8_t size)
{
  if ((x >= width_) || (y >= height_) || ((x + 6 * size - 1) < 0) || ((y + 8 * size - 1) < 0))
  {
    return;
  }

  const bool printable = (character >= 0x20 && character <= 0x7E);
  const uint8_t* glyph = printable ? &FONT_5X7[(character - 0x20) * 5] : &FONT_5X7[0];

  for (int8_t col = 0; col < 5; ++col)
  {
    uint8_t line = glyph[col];
    for (int8_t row = 0; row < 8; ++row, line >>= 1)
    {
      if (line & 0x01)
      {
        if (size == 1)
        {
          drawPixel(static_cast<int16_t>(x + col), static_cast<int16_t>(y + row), color);
        }
        else
        {
          fillRect(static_cast<int16_t>(x + col * size), static_cast<int16_t>(y + row * size), size, size, color);
        }
      }
      else if (background != color)
      {
        if (size == 1)
        {
          drawPixel(static_cast<int16_t>(x + col), static_cast<int16_t>(y + row), background);
        }
        else
        {
          fillRect(static_cast<int16_t>(x + col * size), static_cast<int16_t>(y + row * size), size, size, background);
        }
      }
    }
  }

  if (background != color)
  {
    if (size == 1)
    {
      drawFastVLine(static_cast<int16_t>(x + 5), y, 8, background);
    }
    else
    {
      fillRect(static_cast<int16_t>(x + 5 * size), y, size, static_cast<int16_t>(8 * size), background);
    }
  }
}

size_t Adafruit_GFX::write(uint8_t character)
{
  if (character == '\n')
  {
    cursorX_ = 0;
    cursorY_ = static_cast<int16_t>(cursorY_ + textSize_ * 8);
  }
  else if (character != '\r')
  {
    if (textWrap_ && ((cursorX_ + textSize_ * 6) > width_))
    {
      cursorX_ = 0;
      cursorY_ = static_cast<int16_t>(cursorY_ + textSize_ * 8);
    }
    drawChar(cursorX_, cursorY_, character, textColor_, textBgColor_, textSize_);
    cursorX_ = static_cast<int16_t>(cursorX_ + textSize_ * 6);
  }
  return 1;
}

size_t Adafruit_GFX::print(const char* text)
{
  if (text == nullptr)
  {
    return 0;
  }
  size_t count = 0;
  while (*text != '\0')
  {
    count += write(static_cast<uint8_t>(*text++));
  }
  return count;
}

size_t Adafruit_GFX::print(const String& text)
{
  return print(text.c_str());
}

size_t Adafruit_GFX::print(char character)
{
  return write(static_cast<uint8_t>(character));
}

size_t Adafruit_GFX::print(int value)
{
  char buffer[32];
  std::snprintf(buffer, sizeof(buffer), "%d", value);
  return print(buffer);
}

size_t Adafruit_GFX::print(unsigned int value)
{
  char buffer[32];
  std::snprintf(buffer, sizeof(buffer), "%u", value);
  return print(buffer);
}

size_t Adafruit_GFX::print(long value)
{
  char buffer[32];
  std::snprintf(buffer, sizeof(buffer), "%ld", value);
  return print(buffer);
}

size_t Adafruit_GFX::print(unsigned long value)
{
  char buffer[32];
  std::snprintf(buffer, sizeof(buffer), "%lu", value);
  return print(buffer);
}

size_t Adafruit_GFX::println(const char* text)
{
  size_t count = print(text);
  count += write('\n');
  return count;
}

size_t Adafruit_GFX::println(const String& text)
{
  return println(text.c_str());
}

size_t Adafruit_GFX::printf(const char* format, ...)
{
  if (format == nullptr)
  {
    return 0;
  }
  char buffer[256];
  va_list args;
  va_start(args, format);
  std::vsnprintf(buffer, sizeof(buffer), format, args);
  va_end(args);
  return print(buffer);
}

Adafruit_SH1106G::Adafruit_SH1106G(int16_t width, int16_t height, TwoWire*, int8_t)
  : Adafruit_GFX(width, height)
{
}

bool Adafruit_SH1106G::begin(uint8_t, bool)
{
  clearDisplay();
  contrast_ = 0xFF;
  return true;
}

void Adafruit_SH1106G::clearDisplay()
{
  buffer_.fill(0);
}

void Adafruit_SH1106G::setContrast(uint8_t contrast)
{
  contrast_ = contrast;
}

void Adafruit_SH1106G::drawPixel(int16_t x, int16_t y, uint16_t color)
{
  if (x < 0 || x >= DISPLAY_WIDTH || y < 0 || y >= DISPLAY_HEIGHT)
  {
    return;
  }
  const size_t byteIndex = static_cast<size_t>(y) * (DISPLAY_WIDTH / 8) + static_cast<size_t>(x / 8);
  const uint8_t mask = static_cast<uint8_t>(0x80u >> (x & 7));
  if (color == SH110X_WHITE)
  {
    buffer_[byteIndex] |= mask;
  }
  else if (color == SH110X_BLACK)
  {
    buffer_[byteIndex] &= static_cast<uint8_t>(~mask);
  }
  else
  {
    buffer_[byteIndex] ^= mask;
  }
}

void Adafruit_SH1106G::display()
{
  hostOnOledDisplay(buffer_.data(), buffer_.size(), contrast_);
}
