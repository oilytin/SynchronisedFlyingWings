#include "Hc12Protocol.h"

namespace hc12 {

bool matchesAddress(uint8_t packetAddress, uint8_t wingId) {
  // For even wingId (2, 4, 6, 8): (wingId % 2) + 10 == 10 (kAddrEven).
  // For odd wingId  (1, 3, 5, 7): (wingId % 2) + 10 == 11 (kAddrOdd).
  return packetAddress == wingId ||
         packetAddress == kAddrAll ||
         packetAddress == static_cast<uint8_t>((wingId % 2) + kAddrEven);
}

uint8_t sanitizeMarker(uint8_t value) {
  // Payload bytes must never equal 0x82 or 0x83, otherwise the receiver's parser
  // would mistake an RGB value or parameter for a start/end packet boundary.
  // Nudging them by 1 (0x82->0x81, 0x83->0x84) is imperceptible in LED colors.
  if (value == kStartMarker) {
    return static_cast<uint8_t>(value - 1);
  }
  if (value == kEndMarker) {
    return static_cast<uint8_t>(value + 1);
  }
  return value;
}

size_t encode(const Packet& packet, SaltGenerator saltGenerator, uint8_t outFrame[kFrameSize]) {
  outFrame[0] = kStartMarker;
  outFrame[1] = sanitizeMarker(packet.address);
  outFrame[2] = sanitizeMarker(packet.pattern);
  outFrame[3] = sanitizeMarker(packet.param0);
  outFrame[4] = sanitizeMarker(packet.param1);
  outFrame[5] = sanitizeMarker(packet.param2);

  // Bitwise XOR (^=) combines all 5 payload bytes into a single check byte.
  // If any single bit flips in radio transit, the XOR result changes.
  uint8_t payloadXor = 0;
  for (size_t i = 1; i <= kPayloadBytes; ++i) {
    payloadXor ^= outFrame[i];
  }

  // Pick a random salt byte that is safe (not 0x82/0x83) and does not cancel
  // payloadXor down to 0, because the receiver rejects checksum == 0 to guard
  // against all-zero line noise.
  uint8_t salt = sanitizeMarker(saltGenerator());
  for (uint8_t attempt = 0; attempt < 8 && (payloadXor ^ salt) == 0; ++attempt) {
    salt = sanitizeMarker(saltGenerator());
  }
  if ((payloadXor ^ salt) == 0) {
    // Deterministic fallback in case a custom/test generator repeats a cancelling value.
    salt = sanitizeMarker(static_cast<uint8_t>(salt + 1));
    if ((payloadXor ^ salt) == 0) {
      salt = sanitizeMarker(static_cast<uint8_t>(salt + 2));
    }
  }

  outFrame[6] = salt;
  uint8_t checksum = static_cast<uint8_t>(payloadXor ^ salt);

  // Split the 8-bit checksum (0..255) into two bytes whose sum equals checksum.
  // Because each half is at most 128 (0x80), neither byte can ever collide with
  // the framing markers 0x82 (130) or 0x83 (131).
  outFrame[7] = static_cast<uint8_t>(checksum / 2);
  outFrame[8] = static_cast<uint8_t>(outFrame[7] + (checksum % 2));
  outFrame[9] = kEndMarker;
  return kFrameSize;
}

void Parser::reset() {
  bytesRecvd_ = 0;
  inProgress_ = false;
}

bool Parser::feed(uint8_t byte, Packet& outPacket) {
  // Seeing a start marker always starts (or cleanly restarts) a new frame.
  if (byte == kStartMarker) {
    bytesRecvd_ = 0;
    inProgress_ = true;
  }

  // Ignore stray noise bytes until a start marker has been seen.
  if (!inProgress_) {
    return false;
  }

  buffer_[bytesRecvd_] = byte;
  bytesRecvd_++;

  if (byte == kEndMarker) {
    inProgress_ = false;
    // Reject truncated frames: a valid frame must be exactly kFrameSize (10) bytes.
    if (bytesRecvd_ != kFrameSize) {
      return false;
    }

    // Recompute the XOR checksum over bytes 1..6 (5 payload bytes + 1 salt byte).
    uint8_t checksum = 0;
    for (size_t i = 1; i <= kPayloadBytes + 1; ++i) {
      checksum ^= buffer_[i];
    }

    // Recombine the two split checksum halves (bytes 7 and 8) and verify both
    // match and are non-zero.
    uint16_t receivedChecksum = static_cast<uint16_t>(buffer_[7]) + static_cast<uint16_t>(buffer_[8]);
    if (checksum == 0 || checksum != receivedChecksum) {
      return false;
    }

    outPacket.address = buffer_[1];
    outPacket.pattern = buffer_[2];
    outPacket.param0 = buffer_[3];
    outPacket.param1 = buffer_[4];
    outPacket.param2 = buffer_[5];
    return true;
  }

  // Guard against buffer overflow if an end marker was lost in radio noise.
  if (bytesRecvd_ >= kFrameSize) {
    inProgress_ = false;
  }

  return false;
}

}  // namespace hc12
