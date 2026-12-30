#include <Arduino.h>
#include <FastLED.h>
#include <AceButton.h>

#include "board_config.h"
#include <ColorStepper.h>
#include <Hc12Link.h>
#include <Hc12Protocol.h>

using namespace ace_button;

namespace {

constexpr unsigned long kButtonTimeoutMs = 3000UL;
constexpr unsigned long kButtonIncrementWindowMs = 1500UL;

/* Seven segment bitmask (gfedcba):
          a a a
        f       b
          g g g
        e       c
          d d d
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

constexpr uint8_t kOddEvenTargets[2] = { hc12::kAddrEven, hc12::kAddrOdd };

// Hardware & shared modules
wing_hal::Hc12Link hc12Link(BOARD_HC12_SERIAL, board::kHc12SetPin);
color_utils::ColorStepper colorStepper;
AceButton button(board::kButtonPin);

// Runtime state
uint8_t receivedData[board::kHostChannelsIn] = {};
hc12::Packet txPacket = {};
bool dataReceived = false;
uint8_t totalArrows = 1;
uint32_t lastButtonMs = 0;
bool buttonLatch = false;
bool oddEvenSelect = false;

uint8_t nextRandomSalt() {
  return random8();
}

void displayNumber(uint8_t number) {
  uint8_t mask = kSevenSegDigits[number % 10];
  for (size_t i = 0; i < sizeof(board::kSevenSegPins); ++i) {
    digitalWrite(board::kSevenSegPins[i], bitRead(mask, i));
  }
}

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
    case 3:  // odd wings
      txPacket.address = hc12::kAddrOdd;
      break;
    case 4:  // even wings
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

void sendHc12Frame() {
  uint8_t frame[hc12::kFrameSize];
  size_t len = hc12::encode(txPacket, nextRandomSalt, frame);
  hc12Link.write(frame, len);
}

void handleEvent(AceButton* /*button*/, uint8_t eventType, uint8_t /*buttonState*/) {
  switch (eventType) {
    case AceButton::kEventPressed:
      digitalWrite(LED_BUILTIN, HIGH);
      if (millis() - lastButtonMs < kButtonIncrementWindowMs) {
        totalArrows++;
        if (totalArrows > 8) {
          totalArrows = 1;
        }
      }
      buttonLatch = true;
      lastButtonMs = millis();
      break;
    case AceButton::kEventReleased:
      digitalWrite(LED_BUILTIN, LOW);
      break;
  }
}

}  // namespace

void setup() {
  BOARD_HC12_SERIAL.begin(hc12::kBaudRate);
  hc12Link.beginTransparent(0);
  BOARD_HOST_SERIAL.begin(board::kHostBaud);

  pinMode(LED_BUILTIN, OUTPUT);
  pinMode(board::kButtonPin, INPUT_PULLUP);
  button.setEventHandler(handleEvent);

  for (size_t j = 0; j < sizeof(board::kSevenSegPins); ++j) {
    pinMode(board::kSevenSegPins[j], OUTPUT);
  }
}

void loop() {
  button.check();
  if (millis() - lastButtonMs > kButtonTimeoutMs) {
    buttonLatch = false;
  }

  receiveHostFrame();
  if (dataReceived) {
    processHostFrame();
    sendHc12Frame();
    dataReceived = false;
  }

  displayNumber(buttonLatch ? totalArrows : txPacket.address);
}
