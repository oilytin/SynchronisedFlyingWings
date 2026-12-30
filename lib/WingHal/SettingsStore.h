#pragma once

#include <stddef.h>
#include <stdint.h>

namespace wing_hal {

class SettingsStore {
 public:
  explicit SettingsStore(uint16_t baseAddress) : baseAddress_(baseAddress) {}

  // Reads a version-prefixed struct from non-volatile storage.
  // Returns true if the leading version bytes match and data was loaded.
  bool loadRaw(void* data, size_t size, const char* expectedVersion, size_t versionLen) const;

  // Persists raw struct bytes to non-volatile storage (wear-leveling via update).
  void saveRaw(const void* data, size_t size) const;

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
