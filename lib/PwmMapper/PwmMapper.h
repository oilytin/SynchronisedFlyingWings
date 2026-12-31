#pragma once

#include <stdint.h>

namespace pwm_mapper {

constexpr uint8_t kMinSteps = 1;
constexpr uint8_t kMaxSteps = 8;
constexpr uint8_t kLutRows = kMaxSteps + 1;
constexpr uint8_t kMappedMin = 3;
constexpr uint8_t kMappedMax = 252;
constexpr uint8_t kMappedMid = 127;
constexpr uint16_t kDefaultCenterUs = 1500;
constexpr uint16_t kStickMoveThresholdUs = 100;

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
  uint8_t lut_[kLutRows][3] = {};
  uint8_t current_ = 0;
  uint8_t lastByte_ = kMappedMid;

  uint16_t calStartUs_ = 0;
  bool calLatch_ = false;
  bool stickMoved_ = false;
};

}  // namespace pwm_mapper
