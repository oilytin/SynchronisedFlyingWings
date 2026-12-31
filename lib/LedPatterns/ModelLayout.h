#pragma once

#include <stdint.h>

// =============================================================================
// LedPatterns/ModelLayout — Describing Any Aircraft's LED Strips as Zones
// =============================================================================
// Instead of hardcoding "4 strips of 21 LEDs" inside every animation, each
// aircraft model is described by a lightweight `ModelLayout` containing an
// array of `ZoneDef` strips. That lets the exact same `PatternEngine` drive:
//   - A 4-strip Depron flying wing (84 SK9822 LEDs)
//   - A 2-pixel wingtip-only model (2 WS2811 MOSFET drivers)
//   - A 3-pixel wingtips + tail model (Port, Starboard, Tail)
//   - Any single-strip or custom-zone airframe
//
// All presets are `constexpr` (compile-time constants), so the linker throws
// away every preset your current board does not select—zero wasted Flash/RAM.
// =============================================================================

namespace led_patterns {

// Semantic meaning of a zone, used by renderNavLight() (and any future
// orientation-aware effects) to decide which LEDs show Red, Green, or White.
enum class ZoneRole : uint8_t {
  Generic = 0,
  PortWing,       // Left wing strip (logical 0 = root -> count-1 = tip; outer navTipWidth = Red)
  StarboardWing,  // Right wing strip (logical 0 = root -> count-1 = tip; outer navTipWidth = Green)
  PortTip,        // Dedicated port wingtip LED(s) (entire zone = Red in nav mode)
  StarboardTip,   // Dedicated starboard wingtip LED(s) (entire zone = Green in nav mode)
  Tail,           // Dedicated tail LED(s) (entire zone = White in nav mode)
};

// Describes one contiguous slice of the global FastLED `leds[]` array.
struct ZoneDef {
  uint16_t offset;      // First LED index in the global `leds[]` buffer
  uint16_t count;       // Number of LEDs in this zone
  bool reversed;        // True if logical index 0 (wing root / fire base) is at offset + count - 1
  uint8_t heatChannel;  // Which Fire2012 simulation feeds this zone (same channel = synced fire)
  ZoneRole role;        // Semantic role for navLight() and role-aware patterns
};

// Complete LED geometry description passed to PatternEngine.
struct ModelLayout {
  const ZoneDef* zones; // Pointer to the array of ZoneDef entries for this model
  uint8_t zoneCount;    // Number of entries in `zones`
  uint16_t totalLeds;   // Total LEDs across the whole aircraft (sizes `CRGB leds[]`)
  uint8_t navTipWidth;  // Outer tip LED count for PortWing/StarboardWing (0 = full/auto)
};

namespace presets {

/*
  Original Depron flying wing: 4 strips x 21 LEDs = 84 total (SK9822)

  Physical pixel map (top view, nose up):
         0        83
        /          \
       / /41    42\ \
      / /          \ \
    20/ /            \ \63
       / 21        62 \

  Zone 0: Port front  [0..20],  root=0  -> tip=20 (heatChannel 0)
  Zone 1: Port rear   [21..41], root=41 -> tip=21 (heatChannel 0, reversed)
  Zone 2: Stbd rear   [42..62], root=42 -> tip=62 (heatChannel 1)
  Zone 3: Stbd front  [63..83], root=83 -> tip=63 (heatChannel 1, reversed)

  Front and rear strips on the same wing share a heatChannel so both edges of
  that wing burn together, while port (ch 0) and starboard (ch 1) run
  independently for more organic, non-mirrored flames.
*/
constexpr ZoneDef kDepronWingZones[4] = {
  {  0, 21, false, 0, ZoneRole::PortWing },
  { 21, 21, true,  0, ZoneRole::PortWing },
  { 42, 21, false, 1, ZoneRole::StarboardWing },
  { 63, 21, true,  1, ZoneRole::StarboardWing },
};
constexpr ModelLayout kDepronFlyingWing = { kDepronWingZones, 4, 84, 6 };

// Wing-tip only model: 1 addressable pixel per tip (e.g. WS2811 MOSFET drivers).
// Separate heat channels (0 & 1) let left and right wingtips flicker independently.
constexpr ZoneDef kWingTipsOnlyZones[2] = {
  { 0, 1, false, 0, ZoneRole::PortTip },
  { 1, 1, false, 1, ZoneRole::StarboardTip },
};
constexpr ModelLayout kWingTipsOnly = { kWingTipsOnlyZones, 2, 2, 1 };

// Wing-tip + tail model: 1 addressable pixel per point (PortTip, StarboardTip, Tail).
constexpr ZoneDef kWingTipsAndTailZones[3] = {
  { 0, 1, false, 0, ZoneRole::PortTip },
  { 1, 1, false, 1, ZoneRole::StarboardTip },
  { 2, 1, false, 2, ZoneRole::Tail },
};
constexpr ModelLayout kWingTipsAndTail = { kWingTipsAndTailZones, 3, 3, 1 };

// Generic single-strip preset (21 LEDs; custom boards can define their own ZoneDef/ModelLayout).
constexpr ZoneDef kGenericStripZones[1] = {
  { 0, 21, false, 0, ZoneRole::Generic },
};
constexpr ModelLayout kGenericStrip = { kGenericStripZones, 1, 21, 4 };

}  // namespace presets

}  // namespace led_patterns
