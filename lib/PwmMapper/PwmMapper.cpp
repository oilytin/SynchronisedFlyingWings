#include "PwmMapper.h"

namespace pwm_mapper {

PwmMapper::PwmMapper() {
  rebuildLut();
}

uint8_t PwmMapper::clampSteps(uint8_t steps) {
  if (steps < kMinSteps) {
    return kMinSteps;
  }
  if (steps > kMaxSteps) {
    return kMaxSteps;
  }
  return steps;
}

void PwmMapper::configure(uint8_t steps, uint16_t lowUs, uint16_t highUs) {
  steps_ = clampSteps(steps);
  lowUs_ = lowUs;
  highUs_ = highUs;
  if (current_ >= steps_) {
    current_ = 0;
  }
  rebuildLut();
}

void PwmMapper::setSteps(uint8_t steps) {
  steps_ = clampSteps(steps);
  if (current_ >= steps_) {
    current_ = 0;
  }
  rebuildLut();
}

uint8_t PwmMapper::mapToByte(uint16_t pulseUs) const {
  // Guard against division by zero on a fresh/uncalibrated board where both
  // lowUs_ and highUs_ default to 1500 us.
  if (lowUs_ == highUs_) {
    return kMappedMid;
  }
  // Equivalent to Arduino's map(pulseUs, lowUs_, highUs_, 3, 252) using 32-bit
  // signed math so intermediate products never overflow 16-bit AVR ints.
  int32_t mapped = (static_cast<int32_t>(pulseUs) - static_cast<int32_t>(lowUs_)) *
                   (static_cast<int32_t>(kMappedMax) - static_cast<int32_t>(kMappedMin)) /
                   (static_cast<int32_t>(highUs_) - static_cast<int32_t>(lowUs_)) +
                   static_cast<int32_t>(kMappedMin);
  // Clamp to [3..252] in case a radio temporarily overshoots its calibrated endpoints.
  if (mapped < kMappedMin) {
    return kMappedMin;
  }
  if (mapped > kMappedMax) {
    return kMappedMax;
  }
  return static_cast<uint8_t>(mapped);
}

uint8_t PwmMapper::select(uint8_t pwmByte) {
  lastByte_ = pwmByte;
  if (current_ >= steps_) {
    current_ = 0;
  }
  // Hysteresis check: stay on `current_` until pwmByte moves past its expanded
  // [lower, upper] band. Only then search the nominal boundaries for the new slot.
  if (pwmByte < lut_[current_][1] || pwmByte > lut_[current_][2]) {
    uint8_t i = 0;
    for (i = 0; i < steps_; ++i) {
      if (pwmByte >= lut_[i][0] && pwmByte <= lut_[i + 1][0]) {
        break;
      }
    }
    current_ = (i < steps_) ? i : static_cast<uint8_t>(steps_ - 1);
  }
  return current_;
}

uint8_t PwmMapper::update(uint16_t pulseUs) {
  return select(mapToByte(pulseUs));
}

bool PwmMapper::updateCalibration(uint16_t pulseUs) {
  bool changed = false;
  // On the first frame in Menu 3, snapshot where the stick started so we only
  // wipe the old endpoints if the user actually moves the stick/switch.
  if (!calLatch_) {
    calStartUs_ = pulseUs;
    calLatch_ = true;
  }
  if (!stickMoved_) {
    // Unsigned-safe absolute difference (avoids negative underflow on uint16_t).
    uint16_t diff = (pulseUs > calStartUs_) ? (pulseUs - calStartUs_) : (calStartUs_ - pulseUs);
    if (diff > kStickMoveThresholdUs) {
      stickMoved_ = true;
      lowUs_ = kDefaultCenterUs;
      highUs_ = kDefaultCenterUs;
      changed = true;
    }
  }
  if (stickMoved_) {
    if (pulseUs < lowUs_) {
      lowUs_ = pulseUs;
      changed = true;
    }
    if (pulseUs > highUs_) {
      highUs_ = pulseUs;
      changed = true;
    }
  }
  return changed;
}

void PwmMapper::resetCalibration() {
  calLatch_ = false;
  stickMoved_ = false;
}

void PwmMapper::copyLutTo(uint8_t dest[kLutRows][3]) const {
  for (uint8_t r = 0; r < kLutRows; ++r) {
    dest[r][0] = lut_[r][0];
    dest[r][1] = lut_[r][1];
    dest[r][2] = lut_[r][2];
  }
}

void PwmMapper::rebuildLut() {
  // 12.5% of one step width gives a comfortable overlap at every boundary.
  const uint8_t margin = static_cast<uint8_t>((255 / steps_) / 8);  // 12.5%

  // Nominal division boundaries: e.g. for 3 steps -> 0, 85, 170, 255.
  for (uint8_t y = 0; y <= steps_; ++y) {
    lut_[y][0] = static_cast<uint8_t>((static_cast<uint16_t>(255) * y) / steps_);
  }
  // Lower hysteresis bounds: step 0 starts at 0; higher steps extend down by `margin`.
  lut_[0][1] = 0;
  for (uint8_t y = 1; y < steps_; ++y) {
    lut_[y][1] = static_cast<uint8_t>(lut_[y][0] - margin);
  }
  // Upper hysteresis bounds: each step extends past its upper edge (`lut_[y+1][0]`)
  // by `margin`, while the final step caps cleanly at 255.
  for (uint8_t y = 0; y < steps_ - 1; ++y) {
    lut_[y][2] = static_cast<uint8_t>(lut_[y + 1][0] + margin);
  }
  lut_[steps_ - 1][2] = 255;
}

}  // namespace pwm_mapper
