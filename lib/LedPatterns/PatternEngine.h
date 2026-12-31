#pragma once

#include <FastLED.h>
#include <Hc12Protocol.h>
#include <stdint.h>

#include "ModelLayout.h"

// =============================================================================
// LedPatterns/PatternEngine — Model-Agnostic LED Animation Renderer
// =============================================================================
// Holds all animation state (rotating base hue, Fire2012 heat buffers, Pride
// time accumulators, strobe/blink timers, and wireless packet history) in one
// plain C++ class.
//
// Embedded design note: uses NO dynamic heap allocation (`new`/`malloc`) and NO
// `virtual` functions, keeping ATmega328P RAM predictable and lean.
//
// You can override the Fire2012 heat buffer size via build_flags in
// platformio.ini on bigger MCUs (e.g. -DLED_PATTERNS_MAX_HEAT_CELLS=60 on ESP32).
// =============================================================================

#ifndef LED_PATTERNS_MAX_HEAT_CHANNELS
  #define LED_PATTERNS_MAX_HEAT_CHANNELS 3
#endif

#ifndef LED_PATTERNS_MAX_HEAT_CELLS
  #define LED_PATTERNS_MAX_HEAT_CELLS 21
#endif

namespace led_patterns {

constexpr uint8_t kMaxHeatChannels = LED_PATTERNS_MAX_HEAT_CHANNELS;
constexpr uint16_t kMaxHeatCells = LED_PATTERNS_MAX_HEAT_CELLS;

constexpr uint8_t kDefaultFireCooling = 60;
constexpr uint8_t kDefaultFireSparking = 90;
constexpr uint32_t kDefaultBlinkDurationMs = 500UL;
constexpr uint32_t kDefaultStrobeDurationMs = 1500UL;

// Zero-heap, non-virtual pattern renderer parameterized by a ModelLayout.
class PatternEngine {
 public:
  // `leds` points to the caller's FastLED array (sized to layout.totalLeds).
  PatternEngine(CRGB* leds, const ModelLayout& layout);

  // Advances the base rainbow hue by 1 (call once per animation frame).
  void tickHue() { gHue_++; }
  uint8_t hue() const { return gHue_; }

  // Updates active wireless packet (preserving previous packet so momentary
  // blink/strobe commands automatically revert back when their timer expires).
  void setHc12Packet(const hc12::Packet& packet);
  const hc12::Packet& activePacket() const { return activePacket_; }

  // Renders the active HC-12 wireless pattern (handles momentary blink/strobe timeout & revert).
  // Takes `nowMs` (from millis()) as an argument so PatternEngine has no direct hardware timer calls.
  void renderHc12(uint32_t nowMs);

  // Individual pattern renderers (callable directly by standalone / RC PWM modes)
  void renderSolid(uint8_t r, uint8_t g, uint8_t b);
  void renderSolid(const CRGB& color);
  void renderNavLight();
  void renderFire();
  void renderPride(uint32_t nowMs);
  void renderRainbowWithGlitter(uint8_t stripeDensity, uint8_t chanceOfGlitter);
  void renderConfetti(uint8_t colorVariation, uint8_t fadeAmount);
  void renderSinelon(uint8_t bpmSpeed, uint8_t fadeAmount);
  void renderBpm(uint8_t bpmSpeed, uint8_t stripeWidth);
  void renderJuggle(uint8_t numDots, uint8_t baseBpmSpeed);
  void renderStrobe(uint8_t strobePeriodMs, uint8_t hue, uint8_t sat, uint32_t nowMs);
  void renderBlink(uint8_t r, uint8_t g, uint8_t b, uint32_t nowMs);

  // Flips the burn direction of Fire2012 inside every zone.
  void setFireDirectionReversed(bool reversed) { reverseFire_ = reversed; }

 private:
  void addGlitter(fract8 chanceOfGlitter);
  void updateFireChannel(uint8_t channel, uint16_t cellCount);
  void renderFireZone(const ZoneDef& zone, uint16_t channelCellCount);
  void restorePreviousPacket();

  CRGB* leds_;
  ModelLayout layout_;

  uint8_t heat_[kMaxHeatChannels][kMaxHeatCells] = {};
  hc12::Packet activePacket_ = {};
  hc12::Packet prevPacket_ = {};

  uint8_t gHue_ = 0;
  bool reverseFire_ = false;

  // Pride animation state (kept per-instance instead of function-local statics)
  uint16_t pridePseudotime_ = 0;
  uint16_t prideLastMs_ = 0;
  uint16_t prideHue16_ = 0;

  // Separate timers/latches for momentary blink and strobe so they never collide
  uint32_t blinkStartMs_ = 0;
  uint32_t strobeStartMs_ = 0;
  uint32_t strobeLastToggleMs_ = 0;
  bool blinkActive_ = false;
  bool strobeActive_ = false;
  bool strobeIsOn_ = false;
};

}  // namespace led_patterns
