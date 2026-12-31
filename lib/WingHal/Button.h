#pragma once

#include <stdint.h>

#if defined(ARDUINO)
  #include <Arduino.h>
#endif

// =============================================================================
// WingHal/Button — Software-Debounced Single Button (Short & Long Press)
// =============================================================================
// Mechanical push-buttons physically bounce open/closed for 5-20 ms every time
// you press or release them. Without a hardware capacitor/resistor filter, raw
// digitalRead() calls would see several rapid presses from one tap.
//
// This class replaces AceButton with a tiny ~40-line state machine:
//   - Ignores bounces until the input stays steady for `debounceMs` (50 ms).
//   - Fires `LongPress` once if held for `longPressMs` (850 ms), and suppresses
//     the release event so a long press never also triggers a short press.
//   - Fires `ShortPress` on release if `LongPress` did not fire.
//
// The core update(rawPressed, nowMs) method has no Arduino dependencies so it
// can run on any microcontroller or desktop test; begin()/poll() wrap a pin.
// =============================================================================

namespace wing_hal {

enum class ButtonEvent : uint8_t {
  None = 0,
  ShortPress,
  LongPress,
};

class Button {
 public:
  // Set longPressMs = 0 to disable long-press detection (used on the Teensy TX).
  explicit Button(uint16_t debounceMs = 50, uint16_t longPressMs = 850)
      : debounceMs_(debounceMs), longPressMs_(longPressMs) {}

  void setDebounceMs(uint16_t debounceMs) { debounceMs_ = debounceMs; }
  void setLongPressMs(uint16_t longPressMs) { longPressMs_ = longPressMs; }

  // Zero-HAL state machine update. Call regularly from loop().
  // When longPressMs_ == 0, long-press is disabled and every debounced release emits ShortPress.
  ButtonEvent update(bool rawPressed, uint32_t nowMs) {
    // Restart the debounce timer every time the raw pin reading flickers.
    if (rawPressed != lastRaw_) {
      lastRaw_ = rawPressed;
      lastRawChangeMs_ = nowMs;
    }

    // Only accept a state change once the raw reading has been steady for debounceMs_.
    // Unsigned subtraction (nowMs - lastRawChangeMs_) stays accurate even when
    // millis() wraps back to 0 after ~49.7 days.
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

    // Fire LongPress exactly once while the button is held past longPressMs_.
    if (stablePressed_ && !longPressFired_ && longPressMs_ > 0 &&
        static_cast<uint32_t>(nowMs - pressStartMs_) >= longPressMs_) {
      longPressFired_ = true;
      return ButtonEvent::LongPress;
    }

    return ButtonEvent::None;
  }

  // Returns the current debounced button state (true while held down).
  bool isPressed() const { return stablePressed_; }

#if defined(ARDUINO)
  // Configures the Arduino pin (INPUT_PULLUP for a button wired to GND) and
  // snapshots its boot state so holding the button during power-on won't fire
  // an accidental click when released.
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

  // Convenience helper for Arduino loop(): reads the pin and advances the state machine.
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
