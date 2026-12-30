#include "SettingsStore.h"

#include <EEPROM.h>

namespace wing_hal {

bool SettingsStore::loadRaw(void* data, size_t size, const char* expectedVersion, size_t versionLen) const {
  for (size_t i = 0; i < versionLen; ++i) {
    if (EEPROM.read(static_cast<int>(baseAddress_ + i)) != static_cast<uint8_t>(expectedVersion[i])) {
      return false;
    }
  }
  uint8_t* bytes = static_cast<uint8_t*>(data);
  for (size_t i = 0; i < size; ++i) {
    bytes[i] = EEPROM.read(static_cast<int>(baseAddress_ + i));
  }
  return true;
}

void SettingsStore::saveRaw(const void* data, size_t size) const {
  const uint8_t* bytes = static_cast<const uint8_t*>(data);
  for (size_t i = 0; i < size; ++i) {
    EEPROM.update(static_cast<int>(baseAddress_ + i), bytes[i]);
  }
}

}  // namespace wing_hal
