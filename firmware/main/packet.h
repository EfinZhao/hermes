// The packet format (Packet Spec v1): encode and decode, as plain functions with no hardware
// dependency. messaging/msgcodec.py is the reference; messaging/golden/ is the answer key.
#pragma once

#include <cstddef>
#include <cstdint>

namespace hermes::packet {

// CRC-32 (IEEE, the same as zlib.crc32) of `len` bytes. Pass the previous result as `crc` to
// continue over more bytes. A packet's last 4 bytes are this over everything before them.
uint32_t crc32(const uint8_t* data, size_t len, uint32_t crc = 0);

}  // namespace hermes::packet
