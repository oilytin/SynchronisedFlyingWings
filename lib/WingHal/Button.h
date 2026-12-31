#pragma once

#include <stdint.h>

#if defined(ARDUINO)
  #include <Arduino.h>
#endif

namespace wing_hal {

enum class ButtonEvent : uint8_t {
  None = 0,
  ShortPress,
  LongPress,
};

// Lightweight software-debounced button with short-press and long-press detection.
// Core update(rawPressed, nowMs) has zero HAL dependencies; begin()/poll() wrap Arduino pins.
class Button {
 public:
  explicit Button(uint16_t debounceMs = 50, uint16_t longPressMs = 850)
      : debounceMs_(debounceMs), longPressMs_(longPressMs) {}

  void setDebounceMs(uint16_t debounceMs) { debounceMs_ = debounceMs; }
  void setLongPressMs(uint16_t longPressMs) { longPressMs_ = longPressMs; }

  // Zero-HAL state machine update. Call regularly from loop().
  // When longPressMs_ == 0, long-press is disabled and every debounced release emits ShortPress.
  ButtonEvent update(bool rawPressed, uint32_t nowMs) {
    if (rawPressed != lastRaw_) {
      lastRaw_ = rawPressed;
      lastRawChangeMs_ = nowMs;
    }

    if (rawPressed != stablePressed_ &&
        static_cast<uint32_t>(nowMs - lastRawChangeMs_) >= debounceMs_) {
      stablePressed_ = rawPressed;
      if (stablePressed_) {
        pressStartMs_ = nowMs;
        longPressFired_ = false;
      } else {
        bool wasLong = longPressFired_;
        longPressFired_ = false;
        if (!wasLong) {
          return ButtonEvent::ShortPress;
        }
      }
    }

    if (stablePressed_ && !longPressFired_ && longPressMs_ > 0 &&
        static_cast<uint32_t>(nowMs - pressStartMs_) >= longPressMs_) {
      longPressFired_ = true;
      return ButtonEvent::LongPress;
    }

    return ButtonEvent::None;
  }

  bool isPressed() const { return stablePressed_; }

#if defined(ARDUINO)
  void begin(uint8_t pin, bool activeLow = true) {
    pin_ = pin;
    activeLow_ = activeLow;
    pinMode(pin_, activeLow_ ? INPUT_PULLUP : INPUT);
    bool initial = readRaw();
    lastRaw_ = initial;
    stablePressed_ = initial;
    lastRawChangeMs_ = millis();
    pressStartMs_ = lastRawChangeMs_;
    longPressFired_ = initial;  // Ignore release if held down during boot
  }

  ButtonEvent poll(uint32_t nowMs) {
    return update(readRaw(), nowMs);
  }
#endif

 private:
#if defined(ARDUINO)
  bool readRaw() const {
    return (digitalRead(pin_) == LOW) == activeLow_;
  }

  uint8_t pin_ = 0;
  bool activeLow_ = true;
#endif

  uint16_t debounceMs_;
  uint16_t longPressMs_;
  uint32_t lastRawChangeMs_ = 0;
  uint32_t pressStartMs_ = 0;
  bool lastRaw_ = false;
  bool stablePressed_ = false;
  bool longPressFired_ = false;
};

}  // namespace wing_hal
