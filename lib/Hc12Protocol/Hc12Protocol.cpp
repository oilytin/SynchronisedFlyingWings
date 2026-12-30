#include "Hc12Protocol.h"

namespace hc12 {

bool matchesAddress(uint8_t packetAddress, uint8_t wingId) {
  return packetAddress == wingId ||
         packetAddress == kAddrAll ||
         packetAddress == static_cast<uint8_t>((wingId % 2) + kAddrEven);
}

uint8_t sanitizeMarker(uint8_t value) {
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

  uint8_t payloadXor = 0;
  for (size_t i = 1; i <= kPayloadBytes; ++i) {
    payloadXor ^= outFrame[i];
  }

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
  if (byte == kStartMarker) {
    bytesRecvd_ = 0;
    inProgress_ = true;
  }

  if (!inProgress_) {
    return false;
  }

  buffer_[bytesRecvd_] = byte;
  bytesRecvd_++;

  if (byte == kEndMarker) {
    inProgress_ = false;
    if (bytesRecvd_ != kFrameSize) {
      return false;
    }

    uint8_t checksum = 0;
    for (size_t i = 1; i <= kPayloadBytes + 1; ++i) {
      checksum ^= buffer_[i];
    }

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

  if (bytesRecvd_ >= kFrameSize) {
    inProgress_ = false;
  }

  return false;
}

}  // namespace hc12
