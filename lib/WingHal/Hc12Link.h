#pragma once

#include <Arduino.h>
#include <stddef.h>
#include <stdint.h>

// =============================================================================
// WingHal/Hc12Link — Serial + SET Pin Wrapper for the HC-12 Radio Module
// =============================================================================
// Both the Nano/LGT8F328P receiver (`Serial`) and Teensy LC transmitter
// (`Serial1`) talk to an HC-12 433 MHz transceiver. Wrapping Arduino's generic
// `Stream&` base class lets the exact same link helper work with any hardware
// UART on any MCU, while also managing the optional SET pin (wired on RX,
// -1/unused on TX).
//
// Boot-time AT configuration (`configureBootDefaults()`):
//   Pulling the HC-12 SET pin LOW puts the radio into AT command mode so we
//   can enforce consistent transmit power (`AT+P5`, ~11 dBm — avoids brownouts
//   on BEC rails while giving solid range) and baud rate (`AT+B2400`), then
//   drive SET HIGH and wait >= 80 ms before accepting wireless packets.
// =============================================================================

namespace wing_hal {

class Hc12Link {
 public:
  // `stream` is any Arduino serial port (Serial, Serial1, etc.).
  // `setPin` is the GPIO connected to HC-12 SET, or -1 if not connected.
  explicit Hc12Link(Stream& stream, int8_t setPin = -1)
      : stream_(stream), setPin_(setPin) {}

  // Drives the HC-12 SET pin HIGH to put the module in transparent data mode
  // (as opposed to AT command mode) and waits `settleMs` (datasheet recommends
  // >= 80 ms) before opening UART traffic.
  // Caller configures the baud rate on the concrete port via Serial.begin().
  void beginTransparent(uint16_t settleMs = 80) {
    if (setPin_ >= 0) {
      pinMode(static_cast<uint8_t>(setPin_), OUTPUT);
      digitalWrite(static_cast<uint8_t>(setPin_), HIGH);
      if (settleMs > 0) {
        delay(settleMs);
      }
    }
  }

  // Enters AT command mode (SET LOW), applies boot defaults (`AT+P5` and
  // `AT+B2400`), returns SET HIGH into transparent mode, waits `exitSettleMs`
  // (>= 80 ms per HC-12 datasheet), and discards any "OK+..." reply bytes so
  // they never leak into the wireless packet parser.
  //
  // Caller MUST call Serial.begin(baud) BEFORE calling configureBootDefaults().
  // Safe no-op when `setPin_ < 0` (boards without a wired HC-12 SET pin).
  void configureBootDefaults(uint16_t enterSettleMs = 50,
                             uint16_t cmdWaitMs = 100,
                             uint16_t exitSettleMs = 80) {
    if (setPin_ < 0) {
      return;
    }
    pinMode(static_cast<uint8_t>(setPin_), OUTPUT);
    digitalWrite(static_cast<uint8_t>(setPin_), LOW);
    delay(enterSettleMs);
    drainRx();

    sendAtCommand("AT+P5", cmdWaitMs);
    sendAtCommand("AT+B2400", cmdWaitMs);

    digitalWrite(static_cast<uint8_t>(setPin_), HIGH);
    delay(exitSettleMs);
    drainRx();
  }

  // Sends one AT command while already in AT command mode (SET LOW), waits for
  // UART TX to finish plus `waitMs` for the HC-12 reply, and drains RX.
  void sendAtCommand(const char* cmd, uint16_t waitMs = 100) {
    stream_.print(cmd);
    stream_.print("\r\n");
    stream_.flush();
    delay(waitMs);
    drainRx();
  }

  // Discards any unread bytes currently sitting in the UART receive buffer.
  void drainRx() {
    while (stream_.available() > 0) {
      stream_.read();
    }
  }

  // Switches between AT command mode (SET LOW) and transparent mode (SET HIGH).
  void setCommandMode(bool commandMode) {
    if (setPin_ >= 0) {
      digitalWrite(static_cast<uint8_t>(setPin_), commandMode ? LOW : HIGH);
    }
  }

  int available() { return stream_.available(); }
  int read() { return stream_.read(); }
  size_t write(uint8_t byte) { return stream_.write(byte); }
  size_t write(const uint8_t* data, size_t len) { return stream_.write(data, len); }

 private:
  Stream& stream_;
  int8_t setPin_;
};

}  // namespace wing_hal
