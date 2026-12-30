#pragma once

#include <Arduino.h>
#include <stddef.h>
#include <stdint.h>

namespace wing_hal {

// Thin transport wrapper over an Arduino Stream plus an optional HC-12 SET pin.
class Hc12Link {
 public:
  explicit Hc12Link(Stream& stream, int8_t setPin = -1)
      : stream_(stream), setPin_(setPin) {}

  // Places the HC-12 into transparent data mode (SET HIGH) and waits for settleMs.
  // Caller configures the underlying serial baud rate via Serial/Serial1.begin().
  void beginTransparent(uint16_t settleMs = 80) {
    if (setPin_ >= 0) {
      pinMode(static_cast<uint8_t>(setPin_), OUTPUT);
      digitalWrite(static_cast<uint8_t>(setPin_), HIGH);
      if (settleMs > 0) {
        delay(settleMs);
      }
    }
  }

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
