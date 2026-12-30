#pragma once

#include <stdint.h>

// Teensy LC transmitter:
//   USB Serial  Host lighting controller input (9600 baud)
//   Serial1     HC-12 radio output (2400 baud)
//   D3          Wing count button (INPUT_PULLUP)
//   D4-D10      7-segment display (segments a, b, c, d, e, f, g)

#define BOARD_HOST_SERIAL Serial
#define BOARD_HC12_SERIAL Serial1

namespace board {

constexpr uint32_t kHostBaud = 9600;
constexpr uint8_t kHostChannelsIn = 8;

constexpr uint8_t kButtonPin = 3;
constexpr int8_t kHc12SetPin = -1;  // Not connected on TX hardware

// Seven-segment pins in order: a, b, c, d, e, f, g
constexpr uint8_t kSevenSegPins[7] = { 9, 10, 4, 5, 6, 8, 7 };

}  // namespace board
