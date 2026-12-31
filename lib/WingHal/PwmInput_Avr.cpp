#include "PwmInput.h"

// This implementation targets 8-bit AVR boards (Arduino Nano / Uno / ATmega328P).
// Guarding with `#if defined(__AVR__)` lets WingHal sit in the shared lib/ folder
// without conflicting when compiling for ARM/Teensy or future ESP32 targets.
#if defined(__AVR__)
#include <Arduino.h>

namespace wing_hal {

namespace {

uint8_t gPwmPin = 0;

// `volatile` tells the compiler this variable is modified inside an interrupt
// (ISR) asynchronously from loop(), so it must always re-read it from RAM
// instead of caching an old value in a CPU register.
volatile uint16_t gPwmValueUs = 0;

// Single CHANGE interrupt handler: fires on both rising and falling edges of
// the RC PWM signal. Using uint32_t for micros() math prevents 16-bit rollover
// glitches (~65 ms) and stays safe across the 71-minute 32-bit wrap-around.
void pwmChangeIsr() {
  static uint32_t prevTime = 0;
  static bool gotRising = false;
  uint32_t now = micros();
  if (digitalRead(gPwmPin) == HIGH) {
    // Rising edge: start timing the high pulse.
    prevTime = now;
    gotRising = true;
  } else if (gotRising) {
    // Falling edge after a valid rising edge: calculate pulse width in us.
    uint32_t pulse = now - prevTime;
    if (pulse <= UINT16_MAX) {
      gPwmValueUs = static_cast<uint16_t>(pulse);
    }
    gotRising = false;
  }
}

}  // namespace

void PwmInput::begin(uint8_t pin) {
  gPwmPin = pin;
  pinMode(gPwmPin, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(gPwmPin), pwmChangeIsr, CHANGE);
}

uint16_t PwmInput::readUs() const {
  // On an 8-bit AVR CPU, reading a 16-bit `uint16_t` takes two separate byte
  // instructions. Temporarily pausing interrupts with noInterrupts()/interrupts()
  // ensures the ISR cannot update gPwmValueUs halfway through our read (which
  // would produce a corrupted "torn" value combining old high byte + new low byte).
  noInterrupts();
  uint16_t val = gPwmValueUs;
  interrupts();
  return val;
}

}  // namespace wing_hal
#endif  // defined(__AVR__)
