#pragma once

#include <stddef.h>
#include <stdint.h>

namespace hc12 {

constexpr uint32_t kBaudRate = 2400;
constexpr uint8_t kStartMarker = 0x82;
constexpr uint8_t kEndMarker = 0x83;
constexpr size_t kPayloadBytes = 5;    // address, pattern, param0, param1, param2
constexpr size_t kWireBodyBytes = 8;   // 5 payload + 1 salt + 2 split checksum
constexpr size_t kFrameSize = 10;      // startMarker + 8 body bytes + endMarker

enum Address : uint8_t {
  kAddrAll = 0,
  // 1..8 are individual wing IDs
  kAddrEven = 10,
  kAddrOdd = 11,
};

enum PatternId : uint8_t {
  kPatternSolid = 0,
  kPatternFire = 1,
  kPatternPride = 2,
  kPatternBlink = 3,
  kPatternRainbowGlitter = 4,
  kPatternSinelon = 5,
  kPatternBpm = 6,
  kPatternConfetti = 7,
  kPatternJuggle = 8,
  kPatternStrobe = 9,
  // Host-only pseudo-patterns expanded to kPatternSolid on the transmitter:
  kHostPatternRainbowStep = 10,
  kHostPatternRandomColor = 11,
};

struct Packet {
  uint8_t address;
  uint8_t pattern;
  uint8_t param0;
  uint8_t param1;
  uint8_t param2;
};

using SaltGenerator = uint8_t (*)();

// Returns true when packetAddress targets wingId (1..8):
// exact ID match, broadcast (0), or even/odd group (10 = even, 11 = odd).
bool matchesAddress(uint8_t packetAddress, uint8_t wingId);

// Escapes bytes that would collide with framing markers:
// kStartMarker (0x82) -> 0x81, kEndMarker (0x83) -> 0x84.
uint8_t sanitizeMarker(uint8_t value);

// Encodes packet into a 10-byte HC-12 frame with marker escaping, non-zero XOR salt,
// and split checksum bytes. Always returns kFrameSize.
size_t encode(const Packet& packet, SaltGenerator saltGenerator, uint8_t outFrame[kFrameSize]);

// Byte-at-a-time streaming parser for framed HC-12 packets.
class Parser {
 public:
  void reset();

  // Feeds one wire byte. Returns true and populates outPacket when a complete,
  // length-checked, checksum-valid (non-zero) frame is received.
  bool feed(uint8_t byte, Packet& outPacket);

 private:
  uint8_t buffer_[kFrameSize] = {};
  uint8_t bytesRecvd_ = 0;
  bool inProgress_ = false;
};

}  // namespace hc12
