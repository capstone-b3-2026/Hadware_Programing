#pragma once
// Override per INA219 environment in platformio.ini AFTER measuring hardware.
// Default breakout: address 0x40, shunt marked R100 = 0.1 ohm. Verify the board!
#ifndef REAL_INA219_ADDRESS
#define REAL_INA219_ADDRESS 0x40
#endif
#ifndef REAL_INA219_SHUNT_OHMS
#define REAL_INA219_SHUNT_OHMS 0.1f
#endif
#ifndef REAL_INA219_CURRENT_SIGN
#define REAL_INA219_CURRENT_SIGN 1
#endif
#ifndef REAL_INA219_CURRENT_OFFSET_MA
#define REAL_INA219_CURRENT_OFFSET_MA 0.0f
#endif
#ifndef REAL_INA219_CAPACITY_MAH
#define REAL_INA219_CAPACITY_MAH 0.0f
#endif
#ifndef REAL_INA219_CHARGE_EFFICIENCY
#define REAL_INA219_CHARGE_EFFICIENCY 1.0f
#endif
static_assert(REAL_INA219_ADDRESS >= 0x40 && REAL_INA219_ADDRESS <= 0x4f, "Invalid INA219 address");
static_assert(REAL_INA219_SHUNT_OHMS > 0 && REAL_INA219_SHUNT_OHMS <= 1, "Set actual shunt resistance");
static_assert(REAL_INA219_CURRENT_SIGN == 1 || REAL_INA219_CURRENT_SIGN == -1, "Current sign must be +1 or -1");
static_assert(REAL_INA219_CAPACITY_MAH >= 0 && REAL_INA219_CAPACITY_MAH <= 50000, "Set measured 1S capacity, or 0 if unknown");
static_assert(REAL_INA219_CHARGE_EFFICIENCY > 0 && REAL_INA219_CHARGE_EFFICIENCY <= 1, "Invalid charge efficiency");
#if defined(NODE_ROLE_TRACKER)
static_assert(REAL_BENCH_SOS_COMMANDS == 0, "Disable bench SOS serial commands when INA219 command parser is active");
static_assert(REAL_BATTERY_ADC_PIN == -1, "INA219 and ADC cannot both supply tracker battery");
static_assert(REAL_INA219_ADDRESS != OLED_I2C_ADDRESS, "INA219 address conflicts with OLED");
#endif
