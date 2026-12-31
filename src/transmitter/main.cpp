// =============================================================================
// Ground Transmitter Entrypoint (src/transmitter/main.cpp)
// =============================================================================
// Think of this file as the `.ino` sketch for the Teensy LC ground station.
// It bridges a host lighting controller on USB Serial (9600 baud) to the
// aircraft fleet over an HC-12 433 MHz radio on Serial1 (2400 baud):
//
//   - include/board_config.h -> selects Teensy LC pins (teensy_lc_tx.h)
//   - lib/WingHal/           -> Button (debouncer) & Hc12Link (Serial1 wrapper)
//   - lib/Hc12Protocol/      -> shared 10-byte HC-12 packet encoder & enums
//   - lib/ColorUtils/        -> ColorStepper (expands rainbow/random commands)
//
// See ARCHITECTURE.md in the project root for the big-picture overview.
// =============================================================================

#include <Arduino.h>
#include <FastLED.h>

#include "board_config.h"
#include <Button.h>
#include <ColorStepper.h>
#include <Hc12Link.h>
#include <Hc12Protocol.h>

// Anonymous namespace keeps helper variables/functions private to this file.
namespace {

constexpr uint32_t kButtonTimeoutMs = 3000UL;  // Return 7-seg to target ID after 3 s
constexpr uint16_t kButtonDebounceMs = 50;     // Software debounce for push-button

/* Seven segment bitmask (bit order: g f e d c b a):
          a a a
        f       b
          g g g
        e       c
          d d d
   Index 0 displays 'A' (for All wings), indices 1-9 display digits 1-9.
*/
constexpr uint8_t kSevenSegDigits[10] = {
  0b1110111,  // A (all)
  0b0000110,  // 1
  0b1011011,  // 2
  0b1001111,  // 3
  0b1100110,  // 4
  0b1101101,  // 5
  0b1111101,  // 6
  0b0100111,  // 7
  0b1111111,  // 8
  0b1101111   // 9
};

// Alternated whenever the host requests odd/even toggle (target mode 2).
constexpr uint8_t kOddEvenTargets[2] = { hc12::kAddrEven, hc12::kAddrOdd };

// Hardware drivers and shared modules wired via board_config.h
wing_hal::Hc12Link hc12Link(BOARD_HC12_SERIAL, board::kHc12SetPin);
wing_hal::Button button(kButtonDebounceMs, 0);  // longPressMs = 0 -> short-press only
color_utils::ColorStepper colorStepper;

// Runtime state
uint8_t receivedData[board::kHostChannelsIn] = {}; // Latest 8-byte host serial frame
hc12::Packet txPacket = {};                        // Next 5-byte payload to send over HC-12
bool dataReceived = false;                         // True when a fresh host command is ready
uint8_t totalArrows = 1;                           // Fleet size (1..8) for individual wing cycling
uint32_t lastButtonMs = 0;                         // Timestamp of last button press
bool buttonLatch = false;                          // True while 7-seg is showing totalArrows
bool oddEvenSelect = false;                        // Toggles between even (10) and odd (11)

// Adapter passed to hc12::encode() so Hc12Protocol stays independent of FastLED.
// (FastLED's random8() has multiple overloads, so a tiny wrapper selects the 0-arg one.)
uint8_t nextRandomSalt() {
  return random8();
}

// Drives the 7-segment display pins for digits 0 ('A') through 9.
void displayNumber(uint8_t number) {
  uint8_t mask = kSevenSegDigits[number % 10];
  for (size_t i = 0; i < sizeof(board::kSevenSegPins); ++i) {
    digitalWrite(board::kSevenSegPins[i], bitRead(mask, i));
  }
}

// Reads an 8-byte command frame from the host PC over USB Serial.
// Computes an XOR checksum and only flags `dataReceived = true` if the frame
// is non-zero and differs from the previous frame (prevents flooding the slow
// 2400-baud HC-12 radio with identical repeated host packets).
void receiveHostFrame() {
  static uint8_t checksumPrev = 0;
  if (BOARD_HOST_SERIAL.available() >= board::kHostChannelsIn && !dataReceived) {
    for (uint8_t i = 0; i < board::kHostChannelsIn; ++i) {
      receivedData[i] = static_cast<uint8_t>(BOARD_HOST_SERIAL.read());
    }

    uint8_t checksum = 0;
    for (size_t i = 0; i < sizeof(receivedData); ++i) {
      checksum ^= receivedData[i];
    }
    if (checksum != checksumPrev && checksum != 0) {
      dataReceived = true;
    }
    checksumPrev = checksum;
  }
}

// Translates the raw 8-byte host frame into a 5-byte hc12::Packet:
//   - Byte 0 picks which aircraft to target (cycle 1..totalArrows, All, toggle, Odd, Even)
//   - Byte 1 picks the pattern; host-only modes 10 (rainbow step) and 11 (random color)
//     are resolved into solid RGB right here so every targeted wing gets the same color.
void processHostFrame() {
  switch (receivedData[0]) {
    case 0:  // individual wing cycle
      if (txPacket.address >= totalArrows) {
        txPacket.address = 1;
      } else {
        txPacket.address++;
      }
      break;
    case 1:  // all wings
      txPacket.address = hc12::kAddrAll;
      break;
    case 2:  // odd/even toggle
      oddEvenSelect = !oddEvenSelect;
      txPacket.address = kOddEvenTargets[oddEvenSelect ? 1 : 0];
      break;
    case 3:  // odd wings (11, matching receiver's wingId % 2 + 10)
      txPacket.address = hc12::kAddrOdd;
      break;
    case 4:  // even wings (10, matching receiver's wingId % 2 + 10)
      txPacket.address = hc12::kAddrEven;
      break;
    default:
      txPacket.address = hc12::kAddrAll;
      break;
  }

  if (receivedData[1] == hc12::kHostPatternRainbowStep) {
    CRGB color = colorStepper.nextRainbow(receivedData[2], receivedData[3]);
    txPacket.pattern = hc12::kPatternSolid;
    txPacket.param0 = color.r;
    txPacket.param1 = color.g;
    txPacket.param2 = color.b;
  } else if (receivedData[1] == hc12::kHostPatternRandomColor) {
    CRGB color = colorStepper.nextRandom(receivedData[2]);
    txPacket.pattern = hc12::kPatternSolid;
    txPacket.param0 = color.r;
    txPacket.param1 = color.g;
    txPacket.param2 = color.b;
  } else {
    txPacket.pattern = receivedData[1];
    txPacket.param0 = receivedData[2];
    txPacket.param1 = receivedData[3];
    txPacket.param2 = receivedData[4];
  }
}

// Encodes `txPacket` into a framed 10-byte HC-12 packet (start/end markers,
// marker-safe escaping, non-zero-checksum random salt, split XOR checksum) and
// transmits it over Serial1.
void sendHc12Frame() {
  uint8_t frame[hc12::kFrameSize];
  size_t len = hc12::encode(txPacket, nextRandomSalt, frame);
  hc12Link.write(frame, len);
}

// Polls the debounced wing-count button on D3:
//   - First short press switches the 7-seg to display `totalArrows`.
//   - Subsequent short presses within 3 s increment `totalArrows` (1..8 wrap).
//   - Onboard LED mirrors the debounced button state while held.
void handleButton(uint32_t nowMs) {
  wing_hal::ButtonEvent ev = button.poll(nowMs);
  digitalWrite(LED_BUILTIN, button.isPressed() ? HIGH : LOW);

  if (ev == wing_hal::ButtonEvent::ShortPress) {
    if (buttonLatch) {
      totalArrows++;
      if (totalArrows > 8) {
        totalArrows = 1;
      }
    }
    buttonLatch = true;
    lastButtonMs = nowMs;
  }

  if (buttonLatch && (nowMs - lastButtonMs > kButtonTimeoutMs)) {
    buttonLatch = false;
  }
}

}  // namespace

// Runs once at power-up: opens HC-12 and USB serial ports and configures I/O.
void setup() {
  BOARD_HC12_SERIAL.begin(hc12::kBaudRate);
  hc12Link.beginTransparent(0);
  BOARD_HOST_SERIAL.begin(board::kHostBaud);

  pinMode(LED_BUILTIN, OUTPUT);
  button.begin(board::kButtonPin);

  for (size_t j = 0; j < sizeof(board::kSevenSegPins); ++j) {
    pinMode(board::kSevenSegPins[j], OUTPUT);
  }
}

// Runs continuously: checks the button, forwards new host frames over HC-12,
// and keeps the 7-segment display updated.
void loop() {
  handleButton(millis());

  receiveHostFrame();
  if (dataReceived) {
    processHostFrame();
    sendHc12Frame();
    dataReceived = false;
  }

  displayNumber(buttonLatch ? totalArrows : txPacket.address);
}
