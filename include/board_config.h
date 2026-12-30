#pragma once

#if defined(BOARD_NANO_REV2)
  #include "boards/nano_rev2.h"
#elif defined(BOARD_TEENSY_LC_TX)
  #include "boards/teensy_lc_tx.h"
#else
  #error "No board selected. Define BOARD_NANO_REV2 or BOARD_TEENSY_LC_TX in platformio.ini build_flags."
#endif
