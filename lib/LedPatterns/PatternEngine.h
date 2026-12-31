#pragma once

#include <FastLED.h>
#include <Hc12Protocol.h>
#include <stdint.h>

#include "ModelLayout.h"

// =============================================================================
// LedPatterns/PatternEngine — 2-Layer Model-Agnostic LED Renderer (v2)
// =============================================================================
// Renders every animation frame in four clean stages (right before FastLED.show):
//
//   1. Base Layer (persistent):   draws the active background effect into leds[].
//   2. Night Floor (minFloor):    optional local pilot setting (0..35%) that
//                                 keeps dark/fading pixels from going invisible
//                                 against the night sky (0 = off / pure black).
//   3. Wingtip Anchor (tipAnchor): optional local pilot setting pinning the
//                                 outermost 3-4 wingtip pixels to Nav Red/Green
//                                 or White using ModelLayout's ZoneRole tags.
//   4. Overlay Layer (timed):     one-shot beat hits (Hard Flash, Snap-Fade,
//                                 Burst Strobe) drawn on top. Overlays briefly
//                                 override anchors for crisp musical punch;
//                                 when the timer expires, Base + Floor + Anchor
//                                 are immediately visible underneath with zero
//                                 state copying or revert bugs.
//
// Embedded design note: zero heap allocation (`new`/`malloc`) and no `virtual`
// functions so ATmega328P / LGT8F328P RAM stays lean and predictable.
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
constexpr uint8_t kTipAnchorWidth = 4;            // Outer wingtip pixels pinned by tipAnchor
constexpr uint8_t kMaxMinFloorPercent = 35;       // Upper cap for local night floor (0..35%)

constexpr uint16_t kDefaultHardFlashMs = 180;     // Typical beat flash (100-250 ms)
constexpr uint16_t kDefaultSnapFadeMs = 350;      // Smooth exponential decay (250-500 ms)
constexpr uint16_t kMinBurstStrobeMs = 500;       // Strobe lower cap
constexpr uint16_t kMaxBurstStrobeMs = 2000;      // Strobe safety upper cap
constexpr uint16_t kDefaultBurstStrobeMs = 1500;  // Default burst strobe length
constexpr uint8_t kDefaultStrobePeriodMs = 50;    // Default strobe half-cycle toggle time

// Air-proven Base Layer effects (persistent until replaced by a new Base command).
enum class BaseEffect : uint8_t {
  Solid = 0,        // High-saturation solid fill (p0=R, p1=G, p2=B)
  Pulse = 1,        // Smooth 40%-100% breathe (p0=R, p1=G, p2=B; all 0 = cycle gHue)
  Confetti = 2,     // Colourful pops fading cleanly to black (p0=hueVar, p1=fade)
  Twinkle = 3,      // Dual-tone smooth fade-up/down shimmer (p0=hueA, p1=hueOffset, p2=speed)
  TwoToneSplit = 4, // Crisp Port/Stbd or Root/Tip split (p0=hueA, p1=hueB, p2=0:LR / 1:RootTip)
  WideSweep = 5,    // Glowing 6-8 LED comet bar sweeping across strip (p0=bpm, p1=fade, p2=width)
  Fire = 6,         // Multi-channel Fire2012 (p0=FirePalette: 0 Classic, 1 Ice, 2 Plasma)
  BpmWaves = 7,     // Wide high-contrast BPM stripes (p0=bpm, p1=stripeWidth)
  NavLight = 8,     // Steady role-aware aviation nav lights (Red Port / Green Stbd / White centre)
};

// Selectable palettes for BaseEffect::Fire (zero extra SRAM; computed mathematically).
enum class FirePalette : uint8_t {
  Classic = 0,
  Ice = 1,
  Plasma = 2,
};

// Timed one-shot Overlay Layer effects drawn on top of Base + Floor + Anchors.
enum class OverlayEffect : uint8_t {
  None = 0,
  HardFlash = 1,      // Full-brightness solid colour (typically 100-250 ms)
  SnapFadeFlash = 2,  // Instant peak with smooth exponential decay back to Base (250-500 ms)
  BurstStrobe = 3,    // High-contrast on/off strobe capped to 500-2000 ms
};

// Local per-aircraft pilot accessibility option (applied in post-render stage).
enum class TipAnchorMode : uint8_t {
  Off = 0,    // Full artistic show look
  Nav = 1,    // Outermost 3-4 tip pixels pinned to Red (Port) / Green (Starboard)
  White = 2,  // Outermost 3-4 tip pixels pinned to neutral high-contrast White
};

// Plain C++11 aggregate describing the persistent Base Layer state.
struct BaseSpec {
  BaseEffect effect;
  uint8_t p0;
  uint8_t p1;
  uint8_t p2;
};

// Plain C++11 aggregate describing a timed Overlay Layer hit.
struct OverlaySpec {
  OverlayEffect effect;
  uint8_t r;
  uint8_t g;
  uint8_t b;
  uint16_t durationMs;
  uint8_t periodMs;  // Toggle period in ms (used by BurstStrobe; 0 = default)
};

// Zero-heap, non-virtual 2-layer pattern renderer parameterized by a ModelLayout.
class PatternEngine {
 public:
  // `leds` points to the caller's FastLED array (sized to layout.totalLeds).
  PatternEngine(CRGB* leds, const ModelLayout& layout);

  // Advances the rotating base rainbow hue by 1 (call once per animation frame).
  void tickHue() { gHue_++; }
  uint8_t hue() const { return gHue_; }

  // Layer controls (pure v2 API — ready for Phase 3 WingProtocol & CueScheduler).
  void setBase(const BaseSpec& spec);
  void setBase(BaseEffect effect, uint8_t p0 = 0, uint8_t p1 = 0, uint8_t p2 = 0);
  const BaseSpec& base() const { return base_; }

  void triggerOverlay(const OverlaySpec& spec, uint32_t nowMs);
  void clearOverlay();
  bool isOverlayActive() const { return overlayActive_; }

  // Translates a legacy v1 HC-12 packet into either setBase() or triggerOverlay()
  // so existing v1 ground transmitters work seamlessly during Phase 2.
  void applyHc12Packet(const hc12::Packet& packet, uint32_t nowMs);

  // Local pilot accessibility settings (stored per-aircraft in EEPROM / NVS).
  void setTipAnchor(TipAnchorMode mode) { tipAnchor_ = mode; }
  TipAnchorMode tipAnchor() const { return tipAnchor_; }

  void setMinFloorPercent(uint8_t percent);
  uint8_t minFloorPercent() const { return minFloorPercent_; }

  // Runs the full 4-stage pipeline: Base -> minFloor -> tipAnchor -> Overlay.
  void renderFrame(uint32_t nowMs);

  // Direct helpers for utility screens (menu display, panic nav override, save flash)
  // that intentionally bypass the Base/Overlay/post-processing stack.
  void fillSolid(uint8_t r, uint8_t g, uint8_t b);
  void fillSolid(const CRGB& color);
  void renderNavLight();

  // Flips the burn direction of Fire2012 inside every zone.
  void setFireDirectionReversed(bool reversed) { reverseFire_ = reversed; }

 private:
  // Stage 1: Base Layer renderers
  void renderBase(uint32_t nowMs);
  void renderPulse(uint8_t r, uint8_t g, uint8_t b);
  void renderConfetti(uint8_t colorVariation, uint8_t fadeAmount);
  void renderTwinkle(uint8_t hueA, uint8_t hueOffset, uint8_t speed, uint32_t nowMs);
  void renderTwoToneSplit(uint8_t hueA, uint8_t hueB, uint8_t splitMode);
  void renderWideSweep(uint8_t bpmSpeed, uint8_t fadeAmount, uint8_t barWidth);
  void renderFire(FirePalette palette);
  void renderBpmWaves(uint8_t bpmSpeed, uint8_t stripeWidth);

  // Fire2012 zone & palette helpers
  void updateFireChannel(uint8_t channel, uint16_t cellCount);
  void renderFireZone(const ZoneDef& zone, uint16_t channelCellCount, FirePalette palette);
  static CRGB mapFireColor(uint8_t temperature, FirePalette palette);

  // Stage 2 & 3: Local pilot accessibility post-render passes
  void applyMinFloor();
  void applyTipAnchor();

  // Stage 4: Timed Overlay Layer renderer
  void renderOverlay(uint32_t nowMs);

  CRGB* leds_;
  ModelLayout layout_;

  // Persistent Base Layer state
  BaseSpec base_ = { BaseEffect::Solid, 0, 0, 0 };

  // Timed Overlay Layer state (unsigned elapsed math avoids 49-day rollover bugs)
  OverlaySpec overlay_ = { OverlayEffect::None, 0, 0, 0, 0, 0 };
  uint32_t overlayStartMs_ = 0;
  uint32_t strobeLastToggleMs_ = 0;
  bool overlayActive_ = false;
  bool strobeIsOn_ = false;

  // Local pilot accessibility settings (never sent over radio)
  TipAnchorMode tipAnchor_ = TipAnchorMode::Off;
  uint8_t minFloorPercent_ = 0;  // Default 0%: fading patterns fade cleanly to pure black

  // Shared animation state
  uint8_t heat_[kMaxHeatChannels][kMaxHeatCells] = {};
  uint8_t gHue_ = 0;
  bool reverseFire_ = false;
};

}  // namespace led_patterns
