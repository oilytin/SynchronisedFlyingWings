#pragma once

#include <stdint.h>

// =============================================================================
// Board Definition Stub: ESP32-C3 Super Mini (Phase 4 Target)
// =============================================================================
// Selected when building `-e esp32_c3_rx` (-DBOARD_ESP32_C3_SUPERMINI).
// This is a Phase 1 placeholder reserving Super Mini compatible pins for
// Phase 4 (74AHCT125 5V LED level shifter, Ebyte E07-400MM10S CC1101 SPI,
// ground-only Wi-Fi SoftAP setup portal, and NVS Preferences).
//
// Tentative Super Mini pin allocation (finalized in Phase 4):
//   GPIO0   LED DATA (through 74AHCT125 3.3V -> 5V shifter)
//   GPIO1   LED CLOCK (if SK9822; unused for WS2811/WS2812B)
//   GPIO3   CC1101 GDO0 interrupt / packet ready
//   GPIO4   CC1101 SPI SCK
//   GPIO5   CC1101 SPI MISO
//   GPIO6   CC1101 SPI MOSI
//   GPIO7   CC1101 SPI CS
//   GPIO8   Onboard status LED (active LOW on Super Mini)
//   GPIO9   Button / BOOT pin (active LOW, internal pull-up)
//   GPIO10  RC receiver PWM input (non-strapping pin)
//   GPIO20  HC-12 RX (UART0/Serial0 when USB CDC owns Serial)
//   GPIO21  HC-12 TX (UART0/Serial0 when USB CDC owns Serial)
// =============================================================================

#define BOARD_HC12_SERIAL     Serial0
#define BOARD_LED_CHIPSET     SK9822
#define BOARD_LED_COLOR_ORDER BGR

#if !defined(MODEL_PRESET_DEPRON_WING) && !defined(MODEL_PRESET_WING_TIPS) && \
    !defined(MODEL_PRESET_WING_TIPS_TAIL) && !defined(MODEL_PRESET_GENERIC_STRIP)
  #define MODEL_PRESET_DEPRON_WING
#endif

namespace board {

constexpr uint8_t kPwmInputPin = 10;
constexpr uint8_t kLeftLedDataPin = 0;
constexpr uint8_t kLeftLedClockPin = 1;
constexpr uint8_t kRightLedDataPin = 0;   // Phase 4 will support single-strip LED configs
constexpr uint8_t kRightLedClockPin = 1;
constexpr uint8_t kButtonPin = 9;
constexpr int8_t kHc12SetPin = -1;        // Phase 4: assign if HC-12 fitted instead of CC1101
constexpr uint8_t kPowerIndicatorLedPin = 8;

// CC1101 (Ebyte E07-400MM10S) SPI pins for Phase 4
constexpr uint8_t kCc1101SckPin = 4;
constexpr uint8_t kCc1101MisoPin = 5;
constexpr uint8_t kCc1101MosiPin = 6;
constexpr uint8_t kCc1101CsPin = 7;
constexpr uint8_t kCc1101Gdo0Pin = 3;

constexpr uint8_t kMaxPowerVolts = 5;
constexpr uint32_t kMaxPowerMilliamps = 2000;
constexpr uint8_t kTargetFps = 120;

constexpr uint16_t kEepromConfigStart = 32;

}  // namespace board
