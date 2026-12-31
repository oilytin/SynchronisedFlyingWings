#pragma once

#include <stdint.h>

// ATmega328P Nano (rev 2 hardware):
//   D2   RC PWM input
//   D3   Left wing SK9822 DATA
//   D4   Left wing SK9822 CLOCK
//   D5   Right wing SK9822 DATA
//   D6   Right wing SK9822 CLOCK
//   RX0  HC-12 TX (hardware Serial)
//   TX1  HC-12 RX (hardware Serial)
//   D9   Menu button (INPUT_PULLUP)
//   D12  HC-12 SET pin (HIGH = transparent, LOW = AT command)
//   D13  FastLED max-power indicator LED

#define BOARD_HC12_SERIAL     Serial
#define BOARD_LED_CHIPSET     SK9822
#define BOARD_LED_COLOR_ORDER BGR

// Default model layout preset (override via -DMODEL_PRESET_... in platformio.ini if desired)
#if !defined(MODEL_PRESET_DEPRON_WING) && !defined(MODEL_PRESET_WING_TIPS) && \
    !defined(MODEL_PRESET_WING_TIPS_TAIL) && !defined(MODEL_PRESET_GENERIC_STRIP)
  #define MODEL_PRESET_DEPRON_WING
#endif

namespace board {

constexpr uint8_t kPwmInputPin = 2;
constexpr uint8_t kLeftLedDataPin = 3;
constexpr uint8_t kLeftLedClockPin = 4;
constexpr uint8_t kRightLedDataPin = 5;
constexpr uint8_t kRightLedClockPin = 6;
constexpr uint8_t kButtonPin = 9;
constexpr uint8_t kHc12SetPin = 12;
constexpr uint8_t kPowerIndicatorLedPin = 13;

constexpr uint8_t kMaxPowerVolts = 5;
constexpr uint32_t kMaxPowerMilliamps = 2000;
constexpr uint8_t kTargetFps = 120;

constexpr uint16_t kEepromConfigStart = 32;

}  // namespace board
