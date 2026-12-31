#pragma once

#include <stdint.h>

// =============================================================================
// PwmMapper — RC Pulse Calibration, Mapping & Hysteresis Selector (Zero-HAL)
// =============================================================================
// Standard RC receivers output a 1000..2000 us pulse (centered at 1500 us).
// This class turns that raw microsecond reading into a rock-steady discrete
// switch/slider index (0 .. steps-1, where steps is 1..8 from EEPROM):
//
//   1. Calibration (Menu 3): records the real min/max endpoints of your radio.
//   2. Mapping: linearly maps [lowUs..highUs] into [3..252] with divide-by-zero
//      protection (returns midpoint 127 if not calibrated yet).
//   3. Hysteresis LUT: adds a 12.5% deadband around each step boundary so minor
//      RC signal jitter right on a threshold never causes rapid mode flickering.
//
// Zero Arduino/hardware dependencies — portable to any MCU or host unit test.
// =============================================================================

namespace pwm_mapper {

constexpr uint8_t kMinSteps = 1;
constexpr uint8_t kMaxSteps = 8;
constexpr uint8_t kLutRows = kMaxSteps + 1;     // 9 rows holds boundaries 0..8
constexpr uint8_t kMappedMin = 3;               // Lower clamp of mapped 8-bit value
constexpr uint8_t kMappedMax = 252;             // Upper clamp of mapped 8-bit value
constexpr uint8_t kMappedMid = 127;             // Safe default when lowUs == highUs
constexpr uint16_t kDefaultCenterUs = 1500;     // Standard RC neutral pulse width
constexpr uint16_t kStickMoveThresholdUs = 100; // Travel needed to engage calibration

class PwmMapper {
 public:
  PwmMapper();

  // Configures step count (clamped to 1..8) and calibration range, rebuilding the LUT.
  void configure(uint8_t steps, uint16_t lowUs, uint16_t highUs);

  // Updates step count (clamped to 1..8) and rebuilds the hysteresis LUT.
  void setSteps(uint8_t steps);

  // Maps raw pulse width (us) to [3..252], returning midpoint 127 if lowUs == highUs.
  uint8_t mapToByte(uint16_t pulseUs) const;

  // Selects active division [0..steps-1] with 12.5% hysteresis around boundaries.
  uint8_t select(uint8_t pwmByte);

  // Convenience: maps pulseUs and returns the hysteresis-filtered division index.
  uint8_t update(uint16_t pulseUs);

  // Tracks min/max stick travel once the input moves >100 us from its initial reading.
  // Returns true when calibration engages or when lowUs/highUs expands.
  bool updateCalibration(uint16_t pulseUs);

  // Resets calibration session latches (does not erase captured low/high endpoints).
  void resetCalibration();

  uint8_t steps() const { return steps_; }
  uint16_t lowUs() const { return lowUs_; }
  uint16_t highUs() const { return highUs_; }
  uint8_t lastByte() const { return lastByte_; }

  // Copies the active LUT into an external [9][3] array (e.g. for EEPROM persistence).
  void copyLutTo(uint8_t dest[kLutRows][3]) const;

 private:
  void rebuildLut();
  static uint8_t clampSteps(uint8_t steps);

  uint8_t steps_ = 3;
  uint16_t lowUs_ = kDefaultCenterUs;
  uint16_t highUs_ = kDefaultCenterUs;
  // Lookup table columns for each division `i`:
  //   lut_[i][0] = nominal start value of division i (and lut_[i+1][0] is its end)
  //   lut_[i][1] = lower exit threshold (nominal start - 12.5% hysteresis margin)
  //   lut_[i][2] = upper exit threshold (nominal end   + 12.5% hysteresis margin)
  uint8_t lut_[kLutRows][3] = {};
  uint8_t current_ = 0;
  uint8_t lastByte_ = kMappedMid;

  uint16_t calStartUs_ = 0;
  bool calLatch_ = false;
  bool stickMoved_ = false;
};

}  // namespace pwm_mapper
