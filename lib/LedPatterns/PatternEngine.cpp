#include "PatternEngine.h"

namespace led_patterns {

PatternEngine::PatternEngine(CRGB* leds, const ModelLayout& layout)
    : leds_(leds), layout_(layout) {}

void PatternEngine::setHc12Packet(const hc12::Packet& packet) {
  // Remember what was playing before so momentary effects (blink / strobe)
  // can jump back to it automatically once their duration expires.
  prevPacket_ = activePacket_;
  activePacket_ = packet;
  blinkActive_ = false;
  strobeActive_ = false;
}

void PatternEngine::restorePreviousPacket() {
  // If two blink or strobe packets arrived back-to-back, prevPacket_ would have
  // the same momentary pattern ID and loop forever—fall back to solid red instead.
  if (activePacket_.pattern == prevPacket_.pattern) {
    activePacket_ = {0, hc12::kPatternSolid, 200, 0, 0};
  } else {
    activePacket_ = prevPacket_;
  }
}

void PatternEngine::renderHc12(uint32_t nowMs) {
  // Dense switch over contiguous PatternId enum (0..9): avr-gcc compiles this
  // into a compact Flash jump table with zero SRAM overhead.
  switch (activePacket_.pattern) {
    case hc12::kPatternSolid:
      renderSolid(activePacket_.param0, activePacket_.param1, activePacket_.param2);
      break;
    case hc12::kPatternFire:
      renderFire();
      break;
    case hc12::kPatternPride:
      renderPride(nowMs);
      break;
    case hc12::kPatternBlink:
      renderBlink(activePacket_.param0, activePacket_.param1, activePacket_.param2, nowMs);
      break;
    case hc12::kPatternRainbowGlitter:
      renderRainbowWithGlitter(activePacket_.param0, activePacket_.param1);
      break;
    case hc12::kPatternSinelon:
      renderSinelon(activePacket_.param0, activePacket_.param1);
      break;
    case hc12::kPatternBpm:
      renderBpm(activePacket_.param0, activePacket_.param1);
      break;
    case hc12::kPatternConfetti:
      renderConfetti(activePacket_.param0, activePacket_.param1);
      break;
    case hc12::kPatternJuggle:
      renderJuggle(activePacket_.param0, activePacket_.param1);
      break;
    case hc12::kPatternStrobe:
      renderStrobe(activePacket_.param0, activePacket_.param1, activePacket_.param2, nowMs);
      break;
    default:
      renderSolid(255, 255, 255);
      break;
  }
}

void PatternEngine::renderSolid(uint8_t r, uint8_t g, uint8_t b) {
  if (layout_.totalLeds == 0) {
    return;
  }
  fill_solid(leds_, layout_.totalLeds, CRGB(r, g, b));
}

void PatternEngine::renderSolid(const CRGB& color) {
  if (layout_.totalLeds == 0) {
    return;
  }
  fill_solid(leds_, layout_.totalLeds, color);
}

// Role-aware aviation navigation / panic-mode lights:
//   - Starts with everything White (wing body / fuselage / tail)
//   - Paints PortTip Red and StarboardTip Green
//   - Paints the outer `navTipWidth` pixels of PortWing Red and StarboardWing Green
//   - Falls back gracefully if a model only has Generic strip(s)
void PatternEngine::renderNavLight() {
  if (layout_.totalLeds == 0) {
    return;
  }

  renderSolid(255, 255, 255);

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
        // Outer wingtip occupies the highest logical indices [count - tipCount .. count - 1].
        // When `zone.reversed` is true, those indices map to the low end of the physical strip.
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
    // Graceful fallback when a model only defines Generic strip(s):
    // Red on one end, Green on the other, White in the middle.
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

// Advances one Fire2012 heat buffer by one frame.
// Replaces the old duplicated Fire2012L()/Fire2012R() functions while keeping
// left and right wings on independent channels so they flicker organically.
void PatternEngine::updateFireChannel(uint8_t channel, uint16_t cellCount) {
  if (channel >= kMaxHeatChannels || cellCount == 0) {
    return;
  }
  if (cellCount > kMaxHeatCells) {
    cellCount = kMaxHeatCells;
  }

  uint8_t* heat = heat_[channel];

  // Step 1: Cool down every cell a little.
  // Use at least 7 effective cells so tiny zones (e.g. 1-pixel tips) flicker naturally without
  // cooling overflow or divide-by-zero.
  uint16_t effectiveCells = (cellCount >= 7) ? cellCount : 7;
  uint16_t coolLimit = ((static_cast<uint16_t>(kDefaultFireCooling) * 10) / effectiveCells) + 2;
  uint8_t coolMax = (coolLimit > 255) ? 255 : static_cast<uint8_t>(coolLimit);
  for (uint16_t i = 0; i < cellCount; ++i) {
    heat[i] = qsub8(heat[i], random8(0, coolMax));
  }

  // Step 2: Heat drifts 'up' and diffuses (only applicable when cellCount >= 3).
  for (uint16_t k = cellCount; k > 2; --k) {
    uint16_t idx = static_cast<uint16_t>(k - 1);
    heat[idx] = static_cast<uint8_t>((heat[idx - 1] + heat[idx - 2] + heat[idx - 2]) / 3);
  }

  // Step 3: Randomly ignite new sparks near the bottom (clamped to cellCount so
  // small zones like 1-pixel wingtips never write past the end of their buffer).
  if (random8() < kDefaultFireSparking) {
    uint8_t sparkRange = (cellCount < 7) ? static_cast<uint8_t>(cellCount) : 7;
    uint8_t y = (sparkRange > 1) ? random8(sparkRange) : 0;
    heat[y] = qadd8(heat[y], random8(160, 255));
  }
}

// Maps one heat channel's temperatures onto the physical pixels of a single zone.
void PatternEngine::renderFireZone(const ZoneDef& zone, uint16_t channelCellCount) {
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
    // If a strip is longer than kMaxHeatCells (e.g. a 60-LED single strip on Nano),
    // stretch the simulation smoothly across the strip instead of overflowing heat_[].
    uint16_t heatIdx =
        (count <= channelCellCount)
            ? j
            : static_cast<uint16_t>((static_cast<uint32_t>(j) * channelCellCount) / count);
    CRGB color = HeatColor(heat_[ch][heatIdx]);
    uint16_t logicalIdx = reverseFire_ ? static_cast<uint16_t>((count - 1) - j) : j;
    uint16_t pixelIdx = zone.reversed
                            ? static_cast<uint16_t>(zone.offset + (count - 1) - logicalIdx)
                            : static_cast<uint16_t>(zone.offset + logicalIdx);
    leds_[pixelIdx] = color;
  }
}

void PatternEngine::renderFire() {
  if (layout_.totalLeds == 0 || layout_.zoneCount == 0) {
    return;
  }

  // Determine how many simulation cells each active heat channel needs.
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

  // Step each active heat channel once per frame.
  for (uint8_t ch = 0; ch < kMaxHeatChannels; ++ch) {
    if (channelCells[ch] > 0) {
      updateFireChannel(ch, channelCells[ch]);
    }
  }

  // Paint every zone from its assigned heat channel.
  for (uint8_t z = 0; z < layout_.zoneCount; ++z) {
    const ZoneDef& zone = layout_.zones[z];
    uint8_t ch = zone.heatChannel;
    if (ch >= kMaxHeatChannels) {
      ch = static_cast<uint8_t>(ch % kMaxHeatChannels);
    }
    renderFireZone(zone, channelCells[ch]);
  }
}

void PatternEngine::addGlitter(fract8 chanceOfGlitter) {
  if (layout_.totalLeds == 0) {
    return;
  }
  if (random8() < chanceOfGlitter) {
    leds_[random16(layout_.totalLeds)] += CRGB::White;
  }
}

void PatternEngine::renderRainbowWithGlitter(uint8_t stripeDensity, uint8_t chanceOfGlitter) {
  if (layout_.totalLeds == 0) {
    return;
  }
  fill_rainbow(leds_, layout_.totalLeds, gHue_, stripeDensity);
  addGlitter(chanceOfGlitter);
}

void PatternEngine::renderConfetti(uint8_t colorVariation, uint8_t fadeAmount) {
  if (layout_.totalLeds == 0) {
    return;
  }
  fadeToBlackBy(leds_, layout_.totalLeds, fadeAmount);
  uint16_t pos = random16(layout_.totalLeds);
  leds_[pos] += CHSV(static_cast<uint8_t>(gHue_ + random8(colorVariation)), 200, 255);
}

void PatternEngine::renderSinelon(uint8_t bpmSpeed, uint8_t fadeAmount) {
  if (layout_.totalLeds == 0) {
    return;
  }
  fadeToBlackBy(leds_, layout_.totalLeds, fadeAmount);
  // beatsin16's upper bound is inclusive, so use totalLeds - 1 to stay in bounds.
  uint16_t pos = (layout_.totalLeds > 1) ? beatsin16(bpmSpeed, 0, layout_.totalLeds - 1) : 0;
  leds_[pos] += CHSV(gHue_, 255, 192);
}

void PatternEngine::renderBpm(uint8_t bpmSpeed, uint8_t stripeWidth) {
  if (layout_.totalLeds == 0) {
    return;
  }
  CRGBPalette16 palette = PartyColors_p;
  uint8_t beat = beatsin8(bpmSpeed, 64, 255);
  for (uint16_t i = 0; i < layout_.totalLeds; ++i) {
    leds_[i] = ColorFromPalette(palette, static_cast<uint8_t>(gHue_ + (i * stripeWidth)), beat);
  }
}

void PatternEngine::renderJuggle(uint8_t numDots, uint8_t baseBpmSpeed) {
  if (layout_.totalLeds == 0) {
    return;
  }
  fadeToBlackBy(leds_, layout_.totalLeds, 100);
  uint8_t dothue = 0;
  for (uint8_t i = 0; i < numDots; ++i) {
    // Upper bound is inclusive (totalLeds - 1) so beatsin16 never writes past leds_[].
    uint16_t pos =
        (layout_.totalLeds > 1) ? beatsin16(i + baseBpmSpeed, 0, layout_.totalLeds - 1) : 0;
    leds_[pos] |= CHSV(dothue, 255, 224);
    dothue = static_cast<uint8_t>(dothue + (256 / numDots));
  }
}

// FastLED's classic Pride2015 rainbow wave, adapted to use PatternEngine's
// member variables and `nowMs` instead of global statics / millis().
void PatternEngine::renderPride(uint32_t nowMs) {
  if (layout_.totalLeds == 0) {
    return;
  }

  uint8_t sat8 = beatsin88(87, 220, 250);
  uint8_t brightdepth = beatsin88(341, 96, 224);
  uint16_t brightnessthetainc16 = beatsin88(203, (25 * 256), (40 * 256));
  uint8_t msmultiplier = beatsin88(147, 23, 60);
  uint16_t hue16 = prideHue16_;
  uint16_t hueinc16 = beatsin88(113, 1, 3000);

  uint16_t ms = static_cast<uint16_t>(nowMs);
  uint16_t deltams = static_cast<uint16_t>(ms - prideLastMs_);
  prideLastMs_ = ms;
  pridePseudotime_ = static_cast<uint16_t>(pridePseudotime_ + deltams * msmultiplier);
  prideHue16_ = static_cast<uint16_t>(prideHue16_ + deltams * beatsin88(400, 5, 9));

  uint16_t brightnesstheta16 = pridePseudotime_;
  for (uint16_t i = 0; i < layout_.totalLeds; ++i) {
    hue16 = static_cast<uint16_t>(hue16 + hueinc16);
    uint8_t hue8 = static_cast<uint8_t>(hue16 / 256);
    brightnesstheta16 = static_cast<uint16_t>(brightnesstheta16 + brightnessthetainc16);
    uint16_t b16 = static_cast<uint16_t>(sin16(brightnesstheta16) + 32768);
    uint16_t bri16 = static_cast<uint16_t>((static_cast<uint32_t>(b16) * static_cast<uint32_t>(b16)) / 65536UL);
    uint8_t bri8 = static_cast<uint8_t>((static_cast<uint32_t>(bri16) * brightdepth) / 65536UL);
    bri8 = static_cast<uint8_t>(bri8 + (255 - brightdepth));
    CRGB newcolor = CHSV(hue8, sat8, bri8);
    uint16_t pixelnumber = static_cast<uint16_t>((layout_.totalLeds - 1) - i);
    nblend(leds_[pixelnumber], newcolor, 64);
  }
}

// Momentary strobe: toggles on/off every `strobePeriodMs` for kDefaultStrobeDurationMs
// (1500 ms), then automatically restores the previous wireless pattern.
void PatternEngine::renderStrobe(uint8_t strobePeriodMs, uint8_t hue, uint8_t sat, uint32_t nowMs) {
  if (!strobeActive_) {
    strobeStartMs_ = nowMs;
    strobeActive_ = true;
  }
  if (nowMs - strobeLastToggleMs_ >= strobePeriodMs) {
    if (layout_.totalLeds > 0) {
      fill_solid(leds_, layout_.totalLeds, strobeIsOn_ ? CHSV(0, 0, 0) : CHSV(hue, sat, 255));
    }
    strobeIsOn_ = !strobeIsOn_;
    strobeLastToggleMs_ = nowMs;
  }
  if (strobeActive_ && (nowMs - strobeStartMs_ > kDefaultStrobeDurationMs)) {
    strobeActive_ = false;
    restorePreviousPacket();
  }
}

// Momentary solid flash: holds RGB color for kDefaultBlinkDurationMs (500 ms),
// then automatically restores the previous wireless pattern.
void PatternEngine::renderBlink(uint8_t r, uint8_t g, uint8_t b, uint32_t nowMs) {
  if (!blinkActive_) {
    blinkActive_ = true;
    blinkStartMs_ = nowMs;
    renderSolid(r, g, b);
  } else if (nowMs - blinkStartMs_ > kDefaultBlinkDurationMs) {
    blinkActive_ = false;
    restorePreviousPacket();
  }
}

}  // namespace led_patterns
