#pragma once

#include <stddef.h>
#include <stdint.h>

// =============================================================================
// Hc12Protocol — Shared Wireless Packet Format (Zero Hardware Dependencies)
// =============================================================================
// Both the ground transmitter (Teensy LC) and aircraft receiver (Nano) include
// this library so they always agree on the exact wire format:
//
//   Byte 0:     0x82 (Start Marker)
//   Byte 1:     Target Address (0 = All, 1..8 = Wing ID, 10 = Even, 11 = Odd)
//   Byte 2:     Pattern ID (0..9)
//   Bytes 3..5: Pattern parameters (e.g. R/G/B, BPM/fade, strobe ms/hue/sat)
//   Byte 6:     Random salt byte (ensures repeated commands still look fresh
//               and guarantees the XOR checksum is never 0)
//   Bytes 7..8: Checksum split into two halves (each <= 128, so neither byte
//               can ever accidentally look like 0x82 or 0x83!)
//   Byte 9:     0x83 (End Marker)
//
// Because this library only uses standard C++ integer types (no Arduino.h),
// it compiles identically on AVR, Teensy, ESP32, or a desktop unit test.
// =============================================================================

namespace hc12 {

constexpr uint32_t kBaudRate = 2400;   // HC-12 radio baud rate (long-range FU3/FU4)
constexpr uint8_t kStartMarker = 0x82; // Marks the beginning of a packet on the wire
constexpr uint8_t kEndMarker = 0x83;   // Marks the end of a packet on the wire
constexpr size_t kPayloadBytes = 5;    // address, pattern, param0, param1, param2
constexpr size_t kWireBodyBytes = 8;   // 5 payload + 1 salt + 2 split checksum
constexpr size_t kFrameSize = 10;      // startMarker + 8 body bytes + endMarker

// Special group addresses shared between TX and RX.
// Individual aircraft use wing IDs 1..8 (stored in EEPROM settings[0]).
enum Address : uint8_t {
  kAddrAll = 0,
  // 1..8 are individual wing IDs
  kAddrEven = 10,  // Matches wings 2, 4, 6, 8  (wingId % 2 == 0)
  kAddrOdd = 11,   // Matches wings 1, 3, 5, 7  (wingId % 2 == 1)
};

// Pattern IDs sent in byte 2 of every HC-12 packet.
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
  // Host-only pseudo-patterns: the Teensy TX expands these into RGB values
  // and transmits them over the air as kPatternSolid (0).
  kHostPatternRainbowStep = 10,
  kHostPatternRandomColor = 11,
};

// Unpacked 5-byte command carried inside a 10-byte HC-12 frame.
struct Packet {
  uint8_t address;
  uint8_t pattern;
  uint8_t param0;
  uint8_t param1;
  uint8_t param2;
};

// Function pointer type for supplying random bytes (e.g. FastLED's random8()).
using SaltGenerator = uint8_t (*)();

// Returns true when packetAddress targets wingId (1..8):
// exact ID match, broadcast (0), or even/odd group (10 = even, 11 = odd).
bool matchesAddress(uint8_t packetAddress, uint8_t wingId);

// Escapes bytes that would collide with framing markers:
// kStartMarker (0x82) -> 0x81, kEndMarker (0x83) -> 0x84.
uint8_t sanitizeMarker(uint8_t value);

// Encodes packet into a 10-byte HC-12 frame with marker escaping, non-zero XOR salt,
// and split checksum bytes. Always returns kFrameSize (10).
size_t encode(const Packet& packet, SaltGenerator saltGenerator, uint8_t outFrame[kFrameSize]);

// Byte-at-a-time streaming parser for framed HC-12 packets.
// Feed every incoming serial byte into feed(); it returns true only when a
// complete 10-byte frame arrives with valid markers and matching checksum.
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
