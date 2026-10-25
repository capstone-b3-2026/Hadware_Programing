#pragma once
// Real-only settings; no remote CFG/CFG_ACK. Override with build_flags after
// confirming wiring. -1 means UNWIRED, not GPIO1 and not a simulated sensor.
#ifndef REAL_SOS_BUTTON_PIN
#define REAL_SOS_BUTTON_PIN -1
#endif
#ifndef REAL_BATTERY_ADC_PIN
#define REAL_BATTERY_ADC_PIN -1
#endif
#ifndef REAL_BATTERY_DIVIDER_RATIO
#define REAL_BATTERY_DIVIDER_RATIO 0.0f
#endif
#ifndef REAL_BATTERY_LIION_1S
#define REAL_BATTERY_LIION_1S 0
#endif
#ifndef REAL_TX_POWER_DBM
#define REAL_TX_POWER_DBM 22
#endif
#ifndef REAL_BENCH_SOS_COMMANDS
#define REAL_BENCH_SOS_COMMANDS 0
#endif
constexpr uint32_t REAL_TX_GAP_MS = 350;
constexpr uint32_t REAL_AUX_STABLE_MS = 20;
constexpr uint32_t REAL_RX_PARTIAL_TIMEOUT_MS = 600;
constexpr uint32_t REAL_SOS_RETRY_MS = 5000;
constexpr uint32_t REAL_SOS_SLOW_RETRY_MS = 15000;
constexpr uint32_t REAL_SOS_FAST_ATTEMPTS = 12;
constexpr uint32_t REAL_SOS_PRESS_MS = 1000;
constexpr uint32_t REAL_SOS_CLEAR_PRESS_MS = 5000;
constexpr uint32_t REAL_SOS_DEBOUNCE_MS = 50;
static_assert(REAL_TX_POWER_DBM == 22 || REAL_TX_POWER_DBM == 17 ||
              REAL_TX_POWER_DBM == 13 || REAL_TX_POWER_DBM == 10, "Unsupported E220 power");
#if defined(NODE_ROLE_TRACKER)
static_assert(NODE_ID >= 1 && NODE_ID <= 254, "NODE_ID must match dashboard H01..H254 and be unique");
constexpr bool realReservedPin(int pin) {
  return pin == LORA_TX_PIN || pin == LORA_RX_PIN || pin == LORA_AUX_PIN ||
         pin == LORA_M0_PIN || pin == LORA_M1_PIN || pin == GPS_RX_PIN ||
         pin == GPS_TX_PIN || pin == OLED_SDA_PIN || pin == OLED_SCL_PIN ||
         pin == 0 || pin == 1 || pin == 2 || pin == 3 ||
         (pin >= 6 && pin <= 11) || pin == 12;
}
static_assert(REAL_SOS_BUTTON_PIN == -1 ||
              (REAL_SOS_BUTTON_PIN >= 0 && REAL_SOS_BUTTON_PIN <= 39 &&
               !realReservedPin(REAL_SOS_BUTTON_PIN)), "SOS pin conflicts with existing wiring");
static_assert(REAL_BATTERY_ADC_PIN == -1 ||
              (REAL_BATTERY_ADC_PIN >= 32 && REAL_BATTERY_ADC_PIN <= 39 &&
               !realReservedPin(REAL_BATTERY_ADC_PIN) &&
               REAL_BATTERY_ADC_PIN != REAL_SOS_BUTTON_PIN), "Use an unoccupied ADC1 pin");
static_assert(REAL_BATTERY_ADC_PIN == -1 ||
              (REAL_BATTERY_DIVIDER_RATIO > 0 && REAL_BATTERY_LIION_1S == 1),
              "Battery divider and 1S Li-ion chemistry must be explicitly configured");
#endif
#if defined(NODE_ROLE_RELAY)
static_assert(RELAY_ID > 0 && RELAY_ID < 65535, "Unique relay ID required");
#endif
