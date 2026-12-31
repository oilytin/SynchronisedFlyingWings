#pragma once

#if defined(BOARD_NANO_REV2)
  #include "boards/nano_rev2.h"
#elif defined(BOARD_TEENSY_LC_TX)
  #include "boards/teensy_lc_tx.h"
#else
  #error "No board selected. Define BOARD_NANO_REV2 or BOARD_TEENSY_LC_TX in platformio.ini build_flags."
#endif

// Receiver boards select a ModelLayout preset (transmitter builds do not pull in LedPatterns).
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
