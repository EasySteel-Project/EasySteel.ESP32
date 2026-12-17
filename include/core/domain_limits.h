#pragma once

// --- Round Constants ---
constexpr int MAX_TARGETS = 5;
constexpr int MAX_RECORDED_HITS = 16;
constexpr unsigned long ROUND_TIMEOUT_MS = 30000;
constexpr unsigned long MENU_HOLD_MS = 1500;
constexpr unsigned long START_DELAY_MIN_MS = 1000;
constexpr unsigned long START_DELAY_MAX_MS = 4001; // exclusive upper bound for random()

// --- Timing ---
constexpr unsigned long SENSOR_DEBOUNCE_DELAY_MS = 50;
constexpr unsigned long GLOBAL_CROSSTALK_LIMIT_MS = 25;
constexpr unsigned long LED_BLINK_INTERVAL_MS = 1000;
constexpr unsigned long RED_BLINK_INTERVAL_MS = 100;
constexpr unsigned long PREP_DELAY_CLICK_INTERVAL_MS = 200;
