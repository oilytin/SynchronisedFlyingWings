#pragma once

#include <stddef.h>
#include <stdint.h>

// =============================================================================
// WingHal/SettingsStore — Non-Volatile Config Storage Interface
// =============================================================================
// Saves and loads a configuration struct (Wing ID, Mode, Brightness, PWM
// calibration) across power cycles, checking a short version tag (e.g. "ls4")
// so a brand-new chip or updated struct layout safely keeps its defaults
// instead of loading garbage bytes from blank EEPROM.
//
// Separating this wrapper from main.cpp makes it easy to swap AVR EEPROM
// (SettingsStore_Eeprom.cpp) for ESP32 Preferences/NVS later.
// =============================================================================

namespace wing_hal {

class SettingsStore {
 public:
  explicit SettingsStore(uint16_t baseAddress) : baseAddress_(baseAddress) {}

  // Low-level byte reader implemented in SettingsStore_Eeprom.cpp.
  // Returns true if the leading version bytes match and data was loaded.
  bool loadRaw(void* data, size_t size, const char* expectedVersion, size_t versionLen) const;

  // Low-level byte writer implemented in SettingsStore_Eeprom.cpp.
  void saveRaw(const void* data, size_t size) const;

  // Type-safe convenience wrappers so callers can pass any POD struct directly
  // without manually computing sizeof() or casting pointers.
  template <typename T>
  bool load(T& out, const char* expectedVersion, size_t versionLen) const {
    return loadRaw(&out, sizeof(T), expectedVersion, versionLen);
  }

  template <typename T>
  void save(const T& data) const {
    saveRaw(&data, sizeof(T));
  }

 private:
  uint16_t baseAddress_;
};

}  // namespace wing_hal
