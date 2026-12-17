#pragma once

#include <Arduino.h>

// --- Feature Flags ---
#define USE_DISPLAY 1

// --- Built-in LED ---
#ifndef LED_BUILTIN
#define LED_BUILTIN 2
#endif

// --- Hardware Pins ---
constexpr int SENSOR_PINS[5] = {32, 33, 25, 26, 27}; // Index 0 (GPIO 32) = Stop Plate / Port 1
constexpr int LED_RED_PIN = 4;
constexpr int LED_GRN_PINS[5] = {19, 18, 5, 17, 16};
constexpr int BTN_START_PIN = 14;
constexpr int BTN_STOP_PIN = 12;
constexpr int BTN_RESET_PIN = 13;
constexpr int BUZZER_PIN = 23;
