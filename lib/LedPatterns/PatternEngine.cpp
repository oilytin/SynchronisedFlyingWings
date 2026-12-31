#include "PatternEngine.h"

namespace led_patterns {

PatternEngine::PatternEngine(CRGB* leds, const ModelLayout& layout)
    : leds_(leds), layout_(layout) {}

void PatternEngine::setBase(const BaseSpec& spec) {
  base_ = spec;
}

void PatternEngine::setBase(BaseEffect effect, uint8_t p0, uint8_t p1, uint8_t p2) {
  base_.effect = effect;
  base_.p0 = p0;
  base_.p1 = p1;
  base_.p2 = p2;
}

void PatternEngine::triggerOverlay(const OverlaySpec& spec, uint32_t nowMs) {
  if (spec.effect == OverlayEffect::None) {
    clearOverlay();
    return;
  }

  overlay_ = spec;
  if (overlay_.effect == OverlayEffect::HardFlash) {
    if (overlay_.durationMs == 0) {
      overlay_.durationMs = kDefaultHardFlashMs;
    }
  } else if (overlay_.effect == OverlayEffect::SnapFadeFlash) {
    if (overlay_.durationMs == 0) {
      overlay_.durationMs = kDefaultSnapFadeMs;
    }
  } else if (overlay_.effect == OverlayEffect::BurstStrobe) {
    if (overlay_.durationMs == 0) {
      overlay_.durationMs = kDefaultBurstStrobeMs;
    } else if (overlay_.durationMs < kMinBurstStrobeMs) {
      overlay_.durationMs = kMinBurstStrobeMs;
    } else if (overlay_.durationMs > kMaxBurstStrobeMs) {
      overlay_.durationMs = kMaxBurstStrobeMs;
    }
    if (overlay_.periodMs == 0) {
      overlay_.periodMs = kDefaultStrobePeriodMs;
    }
  }

  overlayStartMs_ = nowMs;
  strobeLastToggleMs_ = nowMs;
  strobeIsOn_ = true;  // Start strobe on a visible flash immediately
  overlayActive_ = true;
}

void PatternEngine::clearOverlay() {
  overlayActive_ = false;
  overlay_.effect = OverlayEffect::None;
}

// Compatibility bridge from v1 HC-12 5-byte packets into the 2-layer engine.
// Notice that Blink (3) and Strobe (9) now fire on the Overlay Layer instead
// of overwriting the Base Layer—so no previous-packet backup or fault-red
// fallback is ever needed!
void PatternEngine::applyHc12Packet(const hc12::Packet& packet, uint32_t nowMs) {
  switch (packet.pattern) {
    case hc12::kPatternSolid:
      setBase(BaseEffect::Solid, packet.param0, packet.param1, packet.param2);
      break;
    case hc12::kPatternFire:
      setBase(BaseEffect::Fire, packet.param0, 0, 0);
      break;
    case hc12::kPatternPride:
      // Legacy Pride maps to dual-tone Twinkle shimmer in the trimmed v2 set.
      setBase(BaseEffect::Twinkle, 0, 96, 2);
      break;
    case hc12::kPatternBlink:
      triggerOverlay({ OverlayEffect::HardFlash, packet.param0, packet.param1, packet.param2, 500, 0 }, nowMs);
      break;
    case hc12::kPatternRainbowGlitter:
      // Legacy Rainbow+Glitter maps to wide high-contrast BPM waves.
      setBase(BaseEffect::BpmWaves, 120, packet.param0 > 0 ? packet.param0 : 4, 0);
      break;
    case hc12::kPatternSinelon:
      setBase(BaseEffect::WideSweep, packet.param0, packet.param1, 7);
      break;
    case hc12::kPatternBpm:
      setBase(BaseEffect::BpmWaves, packet.param0, packet.param1, 0);
      break;
    case hc12::kPatternConfetti:
      setBase(BaseEffect::Confetti, packet.param0, packet.param1, 0);
      break;
    case hc12::kPatternJuggle:
      // Legacy Juggle maps to high-contrast Two-Tone Split.
      setBase(BaseEffect::TwoToneSplit, 0, 128, 0);
      break;
    case hc12::kPatternStrobe: {
      // Legacy v1 Strobe sends (strobePeriodMs, hue, sat); convert HSV -> RGB.
      CRGB rgb;
      hsv2rgb_rainbow(CHSV(packet.param1, packet.param2, 255), rgb);
      triggerOverlay({ OverlayEffect::BurstStrobe, rgb.r, rgb.g, rgb.b, kDefaultBurstStrobeMs, packet.param0 }, nowMs);
      break;
    }
    default:
      setBase(BaseEffect::Solid, 255, 255, 255);
      break;
  }
}

void PatternEngine::setMinFloorPercent(uint8_t percent) {
  minFloorPercent_ = (percent > kMaxMinFloorPercent) ? kMaxMinFloorPercent : percent;
}

// =============================================================================
// Full 4-Stage Frame Pipeline
// =============================================================================
void PatternEngine::renderFrame(uint32_t nowMs) {
  if (layout_.totalLeds == 0) {
    return;
  }

  // Expire finished overlays BEFORE drawing the Base Layer so stateful fading
  // base effects (Confetti / WideSweep) never fade a leftover full-strip flash.
  if (overlayActive_ && (nowMs - overlayStartMs_ >= overlay_.durationMs)) {
    bool wipedBuffer = (overlay_.effect == OverlayEffect::HardFlash ||
                        overlay_.effect == OverlayEffect::BurstStrobe);
    overlayActive_ = false;
    if (wipedBuffer &&
        (base_.effect == BaseEffect::Confetti || base_.effect == BaseEffect::WideSweep)) {
      fillSolid(0, 0, 0);
    }
  }

  // Stage 1: Draw persistent Base Layer
  renderBase(nowMs);

  // Stage 2: Apply optional local night visibility floor (no-op when 0%)
  if (minFloorPercent_ > 0) {
    applyMinFloor();
  }

  // Stage 3: Pin optional local wingtip orientation anchors
  if (tipAnchor_ != TipAnchorMode::Off) {
    applyTipAnchor();
  }

  // Stage 4: Draw active timed Overlay on top (briefly overrides Base & anchors)
  if (overlayActive_) {
    renderOverlay(nowMs);
  }
}

void PatternEngine::fillSolid(uint8_t r, uint8_t g, uint8_t b) {
  if (layout_.totalLeds == 0) {
    return;
  }
  fill_solid(leds_, layout_.totalLeds, CRGB(r, g, b));
}

void PatternEngine::fillSolid(const CRGB& color) {
  if (layout_.totalLeds == 0) {
    return;
  }
  fill_solid(leds_, layout_.totalLeds, color);
}

// =============================================================================
// Stage 1: Base Layer Renderers (Air-Proven Effects 0..8)
// =============================================================================
void PatternEngine::renderBase(uint32_t nowMs) {
  switch (base_.effect) {
    case BaseEffect::Solid:
      fillSolid(base_.p0, base_.p1, base_.p2);
      break;
    case BaseEffect::Pulse:
      renderPulse(base_.p0, base_.p1, base_.p2);
      break;
    case BaseEffect::Confetti:
      renderConfetti(base_.p0 > 0 ? base_.p0 : 64, base_.p1 > 0 ? base_.p1 : 24);
      break;
    case BaseEffect::Twinkle:
      renderTwinkle(base_.p0, base_.p1 > 0 ? base_.p1 : 96, base_.p2 > 0 ? base_.p2 : 2, nowMs);
      break;
    case BaseEffect::TwoToneSplit:
      renderTwoToneSplit(base_.p0, base_.p1, base_.p2);
      break;
    case BaseEffect::WideSweep:
      renderWideSweep(base_.p0 > 0 ? base_.p0 : 35, base_.p1 > 0 ? base_.p1 : 25, base_.p2 > 0 ? base_.p2 : 7);
      break;
    case BaseEffect::Fire: {
      uint8_t palIdx = base_.p0 % 3;
      renderFire(static_cast<FirePalette>(palIdx));
      break;
    }
    case BaseEffect::BpmWaves:
      renderBpmWaves(base_.p0 > 0 ? base_.p0 : 120, base_.p1 > 0 ? base_.p1 : 4);
      break;
    case BaseEffect::NavLight:
      renderNavLight();
      break;
  }
}

// Effect 1: Smooth 40%-100% breathe (never dims all the way to black).
void PatternEngine::renderPulse(uint8_t r, uint8_t g, uint8_t b) {
  CRGB baseColor = (r == 0 && g == 0 && b == 0) ? CRGB(CHSV(gHue_, 255, 255)) : CRGB(r, g, b);
  // 40% of 255 is 102, so beatsin8(30, 102, 255) smoothly breathes between 40% and 100%.
  uint8_t scale = beatsin8(30, 102, 255);
  baseColor.nscale8_video(scale);
  fillSolid(baseColor);
}

// Effect 2: Confetti pops fading cleanly to black (no built-in floor inside the
// pattern itself; pilots who want a night silhouette floor enable `minFloor`).
void PatternEngine::renderConfetti(uint8_t colorVariation, uint8_t fadeAmount) {
  fadeToBlackBy(leds_, layout_.totalLeds, fadeAmount);
  uint16_t pos = random16(layout_.totalLeds);
  leds_[pos] += CHSV(static_cast<uint8_t>(gHue_ + random8(colorVariation)), 220, 255);
}

// Effect 3: Dual-tone smooth fade-up/fade-down shimmer (0 bytes extra SRAM).
void PatternEngine::renderTwinkle(uint8_t hueA, uint8_t hueOffset, uint8_t speed, uint32_t nowMs) {
  uint8_t primaryHue = (hueA == 0) ? gHue_ : hueA;
  uint8_t secondaryHue = static_cast<uint8_t>(primaryHue + hueOffset);
  uint8_t timePhase = static_cast<uint8_t>((nowMs >> 3) * speed);

  for (uint16_t i = 0; i < layout_.totalLeds; ++i) {
    // Deterministic per-LED phase spacing creates organic twinkling without an array.
    uint8_t wave = sin8(static_cast<uint8_t>(timePhase + i * 37));
    // Square the sine wave for crisp peaks and smooth valleys.
    uint8_t bri = scale8(wave, wave);
    uint8_t h = (i & 1) ? secondaryHue : primaryHue;
    leds_[i] = CHSV(h, 240, bri);
  }
}

// Effect 4: Crisp Two-Tone Split (p2 == 0: Left/Right, p2 == 1: Root/Tip).
void PatternEngine::renderTwoToneSplit(uint8_t hueA, uint8_t hueB, uint8_t splitMode) {
  uint8_t hA = (hueA == 0 && hueB == 0) ? gHue_ : hueA;
  uint8_t hB = (hueA == 0 && hueB == 0) ? static_cast<uint8_t>(gHue_ + 128) : hueB;
  CRGB colorA = CHSV(hA, 255, 255);
  CRGB colorB = CHSV(hB, 255, 255);

  if (layout_.zoneCount == 0) {
    uint16_t half = layout_.totalLeds / 2;
    fill_solid(&leds_[0], half, colorA);
    fill_solid(&leds_[half], layout_.totalLeds - half, colorB);
    return;
  }

  for (uint8_t z = 0; z < layout_.zoneCount; ++z) {
    const ZoneDef& zone = layout_.zones[z];
    if (zone.count == 0 || zone.offset >= layout_.totalLeds) {
      continue;
    }
    uint16_t count = zone.count;
    if (zone.offset + count > layout_.totalLeds) {
      count = static_cast<uint16_t>(layout_.totalLeds - zone.offset);
    }

    if (splitMode == 1) {
      // Root/Tip split inside each zone (respects zone.reversed).
      uint16_t half = count / 2;
      for (uint16_t j = 0; j < count; ++j) {
        uint16_t idx = zone.reversed
                           ? static_cast<uint16_t>(zone.offset + (count - 1) - j)
                           : static_cast<uint16_t>(zone.offset + j);
        leds_[idx] = (j < half) ? colorA : colorB;
      }
    } else {
      // Left/Right split using semantic ZoneRole (falls back to strip midpoint for Generic).
      if (zone.role == ZoneRole::PortWing || zone.role == ZoneRole::PortTip) {
        fill_solid(&leds_[zone.offset], count, colorA);
      } else if (zone.role == ZoneRole::StarboardWing || zone.role == ZoneRole::StarboardTip) {
        fill_solid(&leds_[zone.offset], count, colorB);
      } else if (zone.role == ZoneRole::Tail) {
        fill_solid(&leds_[zone.offset], count, blend(colorA, colorB, 128));
      } else {
        uint16_t half = count / 2;
        fill_solid(&leds_[zone.offset], half, colorA);
        fill_solid(&leds_[zone.offset + half], count - half, colorB);
      }
    }
  }
}

// Effect 5: High-visibility Wide Sweep / Comet (6-8 LED glowing bar).
void PatternEngine::renderWideSweep(uint8_t bpmSpeed, uint8_t fadeAmount, uint8_t barWidth) {
  fadeToBlackBy(leds_, layout_.totalLeds, fadeAmount);

  uint16_t width = (barWidth == 0) ? 7 : barWidth;
  if (width > layout_.totalLeds) {
    width = layout_.totalLeds;
  }

  uint16_t maxStart = static_cast<uint16_t>(layout_.totalLeds - width);
  uint16_t start = (maxStart > 0) ? beatsin16(bpmSpeed, 0, maxStart) : 0;

  // Taper ends slightly so the glowing bar reads cleanly in motion.
  for (uint16_t j = 0; j < width; ++j) {
    uint8_t edgeBri = (width >= 4 && (j == 0 || j == width - 1)) ? 140 : 255;
    leds_[start + j] |= CHSV(gHue_, 255, edgeBri);
  }
}

// Effect 6: Multi-palette Fire2012 helpers (zero extra SRAM; pure integer math).
CRGB PatternEngine::mapFireColor(uint8_t t, FirePalette palette) {
  switch (palette) {
    case FirePalette::Ice:
      if (t < 85) {
        return CRGB(0, 0, static_cast<uint8_t>(t * 3));
      } else if (t < 170) {
        uint8_t step = static_cast<uint8_t>((t - 85) * 3);
        return CRGB(0, step, 255);
      } else {
        uint8_t step = static_cast<uint8_t>((t - 170) * 3);
        return CRGB(step, 255, 255);
      }
    case FirePalette::Plasma:
      if (t < 85) {
        return CRGB(static_cast<uint8_t>(t * 2), 0, static_cast<uint8_t>(t * 3));
      } else if (t < 170) {
        uint8_t d = static_cast<uint8_t>(t - 85);
        return CRGB(static_cast<uint8_t>(170 + d), 0, static_cast<uint8_t>(255 - d));
      } else {
        uint8_t d = static_cast<uint8_t>(t - 170);
        return CRGB(255, static_cast<uint8_t>(d * 3), static_cast<uint8_t>(170 - (d * 2)));
      }
    case FirePalette::Classic:
    default:
      return HeatColor(t);
  }
}

void PatternEngine::updateFireChannel(uint8_t channel, uint16_t cellCount) {
  if (channel >= kMaxHeatChannels || cellCount == 0) {
    return;
  }
  if (cellCount > kMaxHeatCells) {
    cellCount = kMaxHeatCells;
  }

  uint8_t* heat = heat_[channel];

  // Step 1: Cool down every cell (clamped effectiveCells >= 7 for tiny zones).
  uint16_t effectiveCells = (cellCount >= 7) ? cellCount : 7;
  uint16_t coolLimit = ((static_cast<uint16_t>(kDefaultFireCooling) * 10) / effectiveCells) + 2;
  uint8_t coolMax = (coolLimit > 255) ? 255 : static_cast<uint8_t>(coolLimit);
  for (uint16_t i = 0; i < cellCount; ++i) {
    heat[i] = qsub8(heat[i], random8(0, coolMax));
  }

  // Step 2: Heat drifts 'up' and diffuses (only when cellCount >= 3).
  for (uint16_t k = cellCount; k > 2; --k) {
    uint16_t idx = static_cast<uint16_t>(k - 1);
    heat[idx] = static_cast<uint8_t>((heat[idx - 1] + heat[idx - 2] + heat[idx - 2]) / 3);
  }

  // Step 3: Randomly ignite sparks near the base (clamped to cellCount).
  if (random8() < kDefaultFireSparking) {
    uint8_t sparkRange = (cellCount < 7) ? static_cast<uint8_t>(cellCount) : 7;
    uint8_t y = (sparkRange > 1) ? random8(sparkRange) : 0;
    heat[y] = qadd8(heat[y], random8(160, 255));
  }
}

void PatternEngine::renderFireZone(const ZoneDef& zone, uint16_t channelCellCount, FirePalette palette) {
  if (zone.count == 0 || zone.offset >= layout_.totalLeds || channelCellCount == 0) {
    return;
  }
  uint8_t ch = zone.heatChannel;
  if (ch >= kMaxHeatChannels) {
    ch = static_cast<uint8_t>(ch % kMaxHeatChannels);
  }
  uint16_t count = zone.count;
  if (zone.offset + count > layout_.totalLeds) {
    count = static_cast<uint16_t>(layout_.totalLeds - zone.offset);
  }

  for (uint16_t j = 0; j < count; ++j) {
    uint16_t heatIdx =
        (count <= channelCellCount)
            ? j
            : static_cast<uint16_t>((static_cast<uint32_t>(j) * channelCellCount) / count);
    CRGB color = mapFireColor(heat_[ch][heatIdx], palette);
    uint16_t logicalIdx = reverseFire_ ? static_cast<uint16_t>((count - 1) - j) : j;
    uint16_t pixelIdx = zone.reversed
                            ? static_cast<uint16_t>(zone.offset + (count - 1) - logicalIdx)
                            : static_cast<uint16_t>(zone.offset + logicalIdx);
    leds_[pixelIdx] = color;
  }
}

void PatternEngine::renderFire(FirePalette palette) {
  if (layout_.totalLeds == 0 || layout_.zoneCount == 0) {
    return;
  }

  uint16_t channelCells[kMaxHeatChannels] = {};
  for (uint8_t z = 0; z < layout_.zoneCount; ++z) {
    const ZoneDef& zone = layout_.zones[z];
    if (zone.count == 0) {
      continue;
    }
    uint8_t ch = zone.heatChannel;
    if (ch >= kMaxHeatChannels) {
      ch = static_cast<uint8_t>(ch % kMaxHeatChannels);
    }
    uint16_t capped = (zone.count > kMaxHeatCells) ? kMaxHeatCells : zone.count;
    if (capped > channelCells[ch]) {
      channelCells[ch] = capped;
    }
  }

  for (uint8_t ch = 0; ch < kMaxHeatChannels; ++ch) {
    if (channelCells[ch] > 0) {
      updateFireChannel(ch, channelCells[ch]);
    }
  }

  for (uint8_t z = 0; z < layout_.zoneCount; ++z) {
    const ZoneDef& zone = layout_.zones[z];
    uint8_t ch = zone.heatChannel;
    if (ch >= kMaxHeatChannels) {
      ch = static_cast<uint8_t>(ch % kMaxHeatChannels);
    }
    renderFireZone(zone, channelCells[ch], palette);
  }
}

// Effect 7: Wide high-contrast BPM Waves.
void PatternEngine::renderBpmWaves(uint8_t bpmSpeed, uint8_t stripeWidth) {
  CRGBPalette16 palette = PartyColors_p;
  uint8_t beat = beatsin8(bpmSpeed, 64, 255);
  for (uint16_t i = 0; i < layout_.totalLeds; ++i) {
    leds_[i] = ColorFromPalette(palette, static_cast<uint8_t>(gHue_ + (i * stripeWidth)), beat);
  }
}

// Effect 8: Role-aware aviation navigation / orientation lights.
void PatternEngine::renderNavLight() {
  if (layout_.totalLeds == 0) {
    return;
  }

  fillSolid(255, 255, 255);

  bool hasExplicitNavRoles = false;
  for (uint8_t z = 0; z < layout_.zoneCount; ++z) {
    const ZoneDef& zone = layout_.zones[z];
    if (zone.count == 0 || zone.offset >= layout_.totalLeds) {
      continue;
    }
    uint16_t count = zone.count;
    if (zone.offset + count > layout_.totalLeds) {
      count = static_cast<uint16_t>(layout_.totalLeds - zone.offset);
    }

    switch (zone.role) {
      case ZoneRole::PortTip:
        hasExplicitNavRoles = true;
        fill_solid(&leds_[zone.offset], count, CRGB(255, 0, 0));
        break;
      case ZoneRole::StarboardTip:
        hasExplicitNavRoles = true;
        fill_solid(&leds_[zone.offset], count, CRGB(0, 255, 0));
        break;
      case ZoneRole::PortWing:
      case ZoneRole::StarboardWing: {
        hasExplicitNavRoles = true;
        const CRGB tipColor =
            (zone.role == ZoneRole::PortWing) ? CRGB(255, 0, 0) : CRGB(0, 255, 0);
        uint16_t tipCount = layout_.navTipWidth;
        if (tipCount == 0 || tipCount > count) {
          tipCount = count;
        }
        for (uint16_t i = static_cast<uint16_t>(count - tipCount); i < count; ++i) {
          uint16_t idx = zone.reversed
                             ? static_cast<uint16_t>(zone.offset + (count - 1) - i)
                             : static_cast<uint16_t>(zone.offset + i);
          leds_[idx] = tipColor;
        }
        break;
      }
      case ZoneRole::Tail:
        hasExplicitNavRoles = true;
        fill_solid(&leds_[zone.offset], count, CRGB(255, 255, 255));
        break;
      case ZoneRole::Generic:
        break;
    }
  }

  if (!hasExplicitNavRoles) {
    if (layout_.totalLeds >= 3) {
      uint16_t tipCount = layout_.navTipWidth;
      if (tipCount == 0 || tipCount * 2 >= layout_.totalLeds) {
        tipCount = layout_.totalLeds / 4;
        if (tipCount == 0) {
          tipCount = 1;
        }
      }
      fill_solid(&leds_[0], tipCount, CRGB(255, 0, 0));
      fill_solid(&leds_[layout_.totalLeds - tipCount], tipCount, CRGB(0, 255, 0));
    } else if (layout_.totalLeds == 2) {
      leds_[0] = CRGB(255, 0, 0);
      leds_[1] = CRGB(0, 255, 0);
    }
  }
}

// =============================================================================
// Stage 2 & 3: Local Per-Aircraft Pilot Accessibility Post-Processing
// =============================================================================

// Guarantees dark/fading Base pixels never drop below `minFloorPercent_` (0..35%).
// Bright pixels stay untouched; dim coloured pixels keep their hue while lifting
// up to `floorVal`; completely dark pixels rest at a soft neutral silhouette.
void PatternEngine::applyMinFloor() {
  uint8_t floorVal = static_cast<uint8_t>((static_cast<uint16_t>(minFloorPercent_) * 255) / 100);
  if (floorVal == 0) {
    return;
  }

  for (uint16_t i = 0; i < layout_.totalLeds; ++i) {
    CRGB& px = leds_[i];
    uint8_t peak = px.r;
    if (px.g > peak) {
      peak = px.g;
    }
    if (px.b > peak) {
      peak = px.b;
    }

    if (peak == 0) {
      px.r = floorVal;
      px.g = floorVal;
      px.b = floorVal;
    } else if (peak < floorVal) {
      px.r = static_cast<uint8_t>((static_cast<uint16_t>(px.r) * floorVal) / peak);
      px.g = static_cast<uint8_t>((static_cast<uint16_t>(px.g) * floorVal) / peak);
      px.b = static_cast<uint8_t>((static_cast<uint16_t>(px.b) * floorVal) / peak);
    }
  }
}

// Pins the outermost 3-4 wingtip pixels (or dedicated tip zones) to steady
// Red/Green (Nav) or White for night-flying orientation.
void PatternEngine::applyTipAnchor() {
  const bool whiteMode = (tipAnchor_ == TipAnchorMode::White);
  const CRGB portColor = whiteMode ? CRGB(255, 255, 255) : CRGB(255, 0, 0);
  const CRGB stbdColor = whiteMode ? CRGB(255, 255, 255) : CRGB(0, 255, 0);

  bool hasWingOrTipRole = false;
  for (uint8_t z = 0; z < layout_.zoneCount; ++z) {
    const ZoneDef& zone = layout_.zones[z];
    if (zone.count == 0 || zone.offset >= layout_.totalLeds) {
      continue;
    }
    uint16_t count = zone.count;
    if (zone.offset + count > layout_.totalLeds) {
      count = static_cast<uint16_t>(layout_.totalLeds - zone.offset);
    }

    if (zone.role == ZoneRole::PortTip || zone.role == ZoneRole::StarboardTip) {
      hasWingOrTipRole = true;
      fill_solid(&leds_[zone.offset], count,
                 (zone.role == ZoneRole::PortTip) ? portColor : stbdColor);
    } else if (zone.role == ZoneRole::PortWing || zone.role == ZoneRole::StarboardWing) {
      hasWingOrTipRole = true;
      const CRGB color = (zone.role == ZoneRole::PortWing) ? portColor : stbdColor;
      uint16_t anchorCount = (count < kTipAnchorWidth) ? count : kTipAnchorWidth;
      for (uint16_t i = static_cast<uint16_t>(count - anchorCount); i < count; ++i) {
        uint16_t idx = zone.reversed
                           ? static_cast<uint16_t>(zone.offset + (count - 1) - i)
                           : static_cast<uint16_t>(zone.offset + i);
        leds_[idx] = color;
      }
    }
  }

  // Graceful fallback for Generic-only single strips
  if (!hasWingOrTipRole) {
    if (layout_.totalLeds >= 8) {
      uint16_t anchorCount = (layout_.totalLeds / 4 < 3) ? (layout_.totalLeds / 4) : 3;
      if (anchorCount == 0) {
        anchorCount = 1;
      }
      fill_solid(&leds_[0], anchorCount, portColor);
      fill_solid(&leds_[layout_.totalLeds - anchorCount], anchorCount, stbdColor);
    } else if (layout_.totalLeds == 2) {
      leds_[0] = portColor;
      leds_[1] = stbdColor;
    }
  }
}

// =============================================================================
// Stage 4: Timed Overlay Layer (Beat Hits)
// =============================================================================
void PatternEngine::renderOverlay(uint32_t nowMs) {
  uint32_t elapsed = nowMs - overlayStartMs_;
  if (elapsed >= overlay_.durationMs) {
    // Timer expired: deactivate overlay so Base + minFloor + tipAnchor show immediately.
    overlayActive_ = false;
    return;
  }

  const CRGB color(overlay_.r, overlay_.g, overlay_.b);
  switch (overlay_.effect) {
    case OverlayEffect::HardFlash:
      fillSolid(color);
      break;

    case OverlayEffect::SnapFadeFlash: {
      // Smooth exponential decay: remaining fraction squared via FastLED scale8().
      uint8_t progress = static_cast<uint8_t>((elapsed * 255UL) / overlay_.durationMs);
      uint8_t rem = static_cast<uint8_t>(255 - progress);
      uint8_t blendAmount = scale8(rem, rem);
      for (uint16_t i = 0; i < layout_.totalLeds; ++i) {
        nblend(leds_[i], color, blendAmount);
      }
      break;
    }

    case OverlayEffect::BurstStrobe:
      if (nowMs - strobeLastToggleMs_ >= overlay_.periodMs) {
        strobeIsOn_ = !strobeIsOn_;
        strobeLastToggleMs_ = nowMs;
      }
      fillSolid(strobeIsOn_ ? color : CRGB::Black);
      break;

    case OverlayEffect::None:
      overlayActive_ = false;
      break;
  }
}

}  // namespace led_patterns
