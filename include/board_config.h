#pragma once

// =============================================================================
// Board Configuration Dispatcher
// =============================================================================
// PlatformIO passes a -DBOARD_... compiler flag from platformio.ini depending
// on which environment you build:
//   - pio run -e receiver_328p         -> defines BOARD_NANO_REV2
//   - pio run -e transmitter_teensylc  -> defines BOARD_TEENSY_LC_TX
//
// This header pulls in only the matching board file from include/boards/ so
// main.cpp never needs hardcoded pin numbers or #ifdef clutter.
// =============================================================================

#if defined(BOARD_NANO_REV2)
  #include "boards/nano_rev2.h"
#elif defined(BOARD_TEENSY_LC_TX)
  #include "boards/teensy_lc_tx.h"
#elif defined(BOARD_ESP32_C3_SUPERMINI)
  #include "boards/esp32_c3_supermini.h"
#else
  #error "No board selected. Define BOARD_NANO_REV2, BOARD_TEENSY_LC_TX, or BOARD_ESP32_C3_SUPERMINI in platformio.ini build_flags."
#endif

// Receiver board headers select a default MODEL_PRESET_* macro (which you can
// also override in platformio.ini with e.g. -DMODEL_PRESET_WING_TIPS).
// Here we turn that macro into a compile-time `board::kModelLayout` constant
// describing the LED strips and zones on the aircraft.
// Transmitter builds do not define any MODEL_PRESET_*, so they skip this block.
#if defined(MODEL_PRESET_DEPRON_WING) || defined(MODEL_PRESET_WING_TIPS) || \
    defined(MODEL_PRESET_WING_TIPS_TAIL) || defined(MODEL_PRESET_GENERIC_STRIP)
  #include <ModelLayout.h>
  namespace board {
  #if defined(MODEL_PRESET_DEPRON_WING)
    constexpr led_patterns::ModelLayout kModelLayout = led_patterns::presets::kDepronFlyingWing;
  #elif defined(MODEL_PRESET_WING_TIPS)
    constexpr led_patterns::ModelLayout kModelLayout = led_patterns::presets::kWingTipsOnly;
  #elif defined(MODEL_PRESET_WING_TIPS_TAIL)
    constexpr led_patterns::ModelLayout kModelLayout = led_patterns::presets::kWingTipsAndTail;
  #elif defined(MODEL_PRESET_GENERIC_STRIP)
    constexpr led_patterns::ModelLayout kModelLayout = led_patterns::presets::kGenericStrip;
  #endif
  }  // namespace board
#endif
