#pragma once

#include <stdint.h>

// =============================================================================
// Board Definition: Arduino Nano ATmega328P (Rev 2 Hardware)
// =============================================================================
// Selected automatically when building `-e receiver_328p` (-DBOARD_NANO_REV2).
//
// Physical wiring:
//   D2   RC receiver PWM signal (interrupt-capable pin INT0)
//   D3   Left wing SK9822 LED DATA
//   D4   Left wing SK9822 LED CLOCK
//   D5   Right wing SK9822 LED DATA
//   D6   Right wing SK9822 LED CLOCK
//   RX0  Connected to HC-12 TX (uses hardware Serial for reliable 2400 baud RX)
//   TX1  Connected to HC-12 RX
//   D9   Momentary menu push-button wired to GND (uses internal pull-up)
//   D12  HC-12 SET pin (HIGH = transparent radio mode, LOW = AT command mode)
//   D13  Onboard LED used by FastLED to indicate when power limiting is active
// =============================================================================

// Macros are used for tokens that FastLED / Arduino expect as symbols rather
// than integer constants (serial object name, LED chipset, and RGB byte order).
#define BOARD_HC12_SERIAL     Serial
#define BOARD_LED_CHIPSET     SK9822
#define BOARD_LED_COLOR_ORDER BGR

// Default aircraft LED geometry. If you flash this Nano for a different model
// (such as 2-LED wingtips), add `-DMODEL_PRESET_WING_TIPS` to build_flags in
// platformio.ini and this default will automatically step aside.
#if !defined(MODEL_PRESET_DEPRON_WING) && !defined(MODEL_PRESET_WING_TIPS) && \
    !defined(MODEL_PRESET_WING_TIPS_TAIL) && !defined(MODEL_PRESET_GENERIC_STRIP)
  #define MODEL_PRESET_DEPRON_WING
#endif

// Grouping constants in `namespace board` keeps them neatly scoped as
// `board::kButtonPin`, etc., and `constexpr` lets the compiler inline them
// with zero RAM cost (similar to #define, but with proper type checking).
namespace board {

constexpr uint8_t kPwmInputPin = 2;          // RC PWM pulse input (D2 / INT0)
constexpr uint8_t kLeftLedDataPin = 3;       // Left wing strip data line
constexpr uint8_t kLeftLedClockPin = 4;      // Left wing strip clock line
constexpr uint8_t kRightLedDataPin = 5;      // Right wing strip data line
constexpr uint8_t kRightLedClockPin = 6;     // Right wing strip clock line
constexpr uint8_t kButtonPin = 9;            // Menu button (active LOW to GND)
constexpr uint8_t kHc12SetPin = 12;          // HC-12 transparent/command mode pin
constexpr uint8_t kPowerIndicatorLedPin = 13;// FastLED power-limiter indicator LED

constexpr uint8_t kMaxPowerVolts = 5;        // BEC supply voltage for power limiter
constexpr uint32_t kMaxPowerMilliamps = 2000;// Max LED current draw (2 A)
constexpr uint8_t kTargetFps = 120;          // Animation frame rate (frames/sec)

constexpr uint16_t kEepromConfigStart = 32;  // Starting byte address in EEPROM

}  // namespace board
