#pragma once

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>

#define HIGH 1
#define LOW 0
#define INPUT 0
#define OUTPUT 1
#define INPUT_PULLUP 2
#define RISING 1
#define IRAM_ATTR
#define F(s) (s)

using String = std::string;

unsigned long millis();
unsigned long micros();
void delay(unsigned long milliseconds);
uint32_t esp_random();
int digitalRead(int pin);
void digitalWrite(int pin, int value);
void hostSetPin(int pin, bool down);
inline void pinMode(int, int) {}
inline int digitalPinToInterrupt(int pin) { return pin; }
inline void attachInterrupt(int, void (*)(), int) {}
inline void detachInterrupt(int) {}
inline long random(long minimum, long maximum)
{
  return minimum + esp_random() % (maximum - minimum);
}

class HostSerial
{
public:
  template<typename T> void print(const T& value) { std::cout << value; }
  template<typename T> void println(const T& value) { std::cout << value << std::endl; }
  void println() { std::cout << std::endl; }
  template<typename... T> void printf(const char* format, T... arguments)
  {
    std::printf(format, arguments...);
  }
};

extern HostSerial Serial;

struct HostEsp
{
  void restart() { std::exit(0); }
};
extern HostEsp ESP;
