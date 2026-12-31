#pragma once

#include <stdint.h>

namespace led_patterns {

enum class ZoneRole : uint8_t {
  Generic = 0,
  PortWing,       // Left wing strip (logical 0 = root -> count-1 = tip; outer navTipWidth = Red)
  StarboardWing,  // Right wing strip (logical 0 = root -> count-1 = tip; outer navTipWidth = Green)
  PortTip,        // Dedicated port wingtip LED(s) (entire zone = Red in nav mode)
  StarboardTip,   // Dedicated starboard wingtip LED(s) (entire zone = Green in nav mode)
  Tail,           // Dedicated tail LED(s) (entire zone = White in nav mode)
};

struct ZoneDef {
  uint16_t offset;      // Starting index in global CRGB buffer
  uint16_t count;       // Number of LEDs in this zone
  bool reversed;        // True if logical index 0 maps to offset + count - 1
  uint8_t heatChannel;  // Fire2012 heat buffer channel (zones sharing a channel stay in sync)
  ZoneRole role;        // Semantic role for navLight() and role-aware patterns
};

struct ModelLayout {
  const ZoneDef* zones;
  uint8_t zoneCount;
  uint16_t totalLeds;
  uint8_t navTipWidth;  // Outer tip LED count for PortWing/StarboardWing (0 = full/auto)
};

namespace presets {

// Original Depron flying wing: 4 strips x 21 LEDs = 84 total (SK9822)
//   Zone 0: Port front  [0..20],  root=0  -> tip=20 (heatChannel 0)
//   Zone 1: Port rear   [21..41], root=41 -> tip=21 (heatChannel 0, reversed)
//   Zone 2: Stbd rear   [42..62], root=42 -> tip=62 (heatChannel 1)
//   Zone 3: Stbd front  [63..83], root=83 -> tip=63 (heatChannel 1, reversed)
constexpr ZoneDef kDepronWingZones[4] = {
  {  0, 21, false, 0, ZoneRole::PortWing },
  { 21, 21, true,  0, ZoneRole::PortWing },
  { 42, 21, false, 1, ZoneRole::StarboardWing },
  { 63, 21, true,  1, ZoneRole::StarboardWing },
};
constexpr ModelLayout kDepronFlyingWing = { kDepronWingZones, 4, 84, 6 };

// Wing-tip only model: 1 addressable pixel per tip (e.g. WS2811 MOSFET drivers)
constexpr ZoneDef kWingTipsOnlyZones[2] = {
  { 0, 1, false, 0, ZoneRole::PortTip },
  { 1, 1, false, 1, ZoneRole::StarboardTip },
};
constexpr ModelLayout kWingTipsOnly = { kWingTipsOnlyZones, 2, 2, 1 };

// Wing-tip + tail model: 1 addressable pixel per point (PortTip, StarboardTip, Tail)
constexpr ZoneDef kWingTipsAndTailZones[3] = {
  { 0, 1, false, 0, ZoneRole::PortTip },
  { 1, 1, false, 1, ZoneRole::StarboardTip },
  { 2, 1, false, 2, ZoneRole::Tail },
};
constexpr ModelLayout kWingTipsAndTail = { kWingTipsAndTailZones, 3, 3, 1 };

// Generic single-strip preset (21 LEDs; custom boards can define their own ZoneDef/ModelLayout)
constexpr ZoneDef kGenericStripZones[1] = {
  { 0, 21, false, 0, ZoneRole::Generic },
};
constexpr ModelLayout kGenericStrip = { kGenericStripZones, 1, 21, 4 };

}  // namespace presets

}  // namespace led_patterns
