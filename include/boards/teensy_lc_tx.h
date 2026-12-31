#pragma once

#include <stdint.h>

// =============================================================================
// Board Definition: Teensy LC Ground Transmitter
// =============================================================================
// Selected automatically when building `-e transmitter_teensylc`
// (-DBOARD_TEENSY_LC_TX).
//
// Physical wiring:
//   USB Serial  Receives 8-byte lighting commands from the host PC (9600 baud)
//   Serial1     Sends framed 10-byte radio packets to the HC-12 (2400 baud)
//   D3          Momentary button to GND for setting total wing count (1-8)
//   D4-D10      7-segment LED display showing target wing ID or wing count
//   LED_BUILTIN Onboard Teensy LED mirrors button press state
// =============================================================================

#define BOARD_HOST_SERIAL Serial
#define BOARD_HC12_SERIAL Serial1

namespace board {

constexpr uint32_t kHostBaud = 9600;         // USB serial baud rate from host PC
constexpr uint8_t kHostChannelsIn = 8;       // Bytes per command frame from host

constexpr uint8_t kButtonPin = 3;            // Wing-count button (active LOW)
constexpr int8_t kHc12SetPin = -1;           // -1 means HC-12 SET pin is not wired

// Arduino pin numbers for the 7-segment display in bit order: a, b, c, d, e, f, g
constexpr uint8_t kSevenSegPins[7] = { 9, 10, 4, 5, 6, 8, 7 };

}  // namespace board
