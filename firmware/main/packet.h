// The packet format (Packet Spec v1): encode and decode, as plain functions with no hardware
// dependency. messaging/msgcodec.py is the reference; messaging/golden/ is the answer key.
//
// A packet is a 20-byte header, then record_count fixed-size records, then a CRC-32 of everything
// before it. Every field is little-endian. Nothing here allocates memory or uses exceptions.
#pragma once

#include <cstddef>
#include <cstdint>

namespace hermes::packet {

constexpr uint16_t kMagic = 0x4D48;  // bytes 48 4D on the wire, ASCII "HM"
constexpr uint8_t kFormatVersion = 1;
constexpr size_t kHeaderSize = 20;
constexpr size_t kCrcSize = 4;
constexpr size_t kOverhead = kHeaderSize + kCrcSize;
constexpr size_t kMaxPacketBytes = 1200;  // default max_packet_bytes (130 DATA records)

enum class MsgType : uint8_t {
  kData = 0,
  kConfig = 1,
  kCommand = 2,    // reserved: receivers must reject it
  kAck = 3,
  kHeartbeat = 4,  // reserved
  kRawCan = 5,
};

constexpr uint8_t kFlagBackfill = 0x01;  // buffered (ring buffer or SD) and sent late

// Quality bits of a DATA record.
constexpr uint8_t kQualityInvalid = 0x01;  // value must not be used
constexpr uint8_t kQualityStale = 0x02;    // source stopped updating; last known value
constexpr uint8_t kQualityClamped = 0x04;  // value was outside the registry min/max
constexpr uint8_t kQualityFault = 0x08;    // the source reported a fault

constexpr uint32_t kCanExtended = 0x80000000;  // bit 31 of RawCanRecord::can_id: 29-bit id

// Record sizes on the wire.
constexpr size_t kDataRecordSize = 9;
constexpr size_t kConfigRecordSize = 6;
constexpr size_t kAckRecordSize = 5;
constexpr size_t kRawCanRecordSize = 16;

// Size of one record of `type`, or 0 if the type has no record layout (COMMAND, HEARTBEAT, unknown).
size_t record_size(MsgType type);

struct Header {
  MsgType msg_type;
  uint8_t device_id;
  uint8_t flags;
  uint16_t registry_version;
  uint32_t seq;
  uint32_t base_ms;
  uint16_t record_count;
  uint16_t payload_len;
};

struct DataRecord {
  uint16_t channel_id;
  uint16_t dt_ms;  // time after the packet's base_ms
  float value;
  uint8_t quality;
};

struct ConfigRecord {
  uint16_t param_id;
  float value;
};

struct AckRecord {
  uint32_t acked_seq;
  uint8_t status;
};

struct RawCanRecord {
  uint16_t dt_ms;
  uint32_t can_id;  // kCanExtended set for a 29-bit id
  uint8_t bus;
  uint8_t dlc;
  uint8_t data[8];  // bytes past dlc are 0
};

// The header fields a sender chooses. msg_type, record_count and payload_len follow from the records.
struct PacketInfo {
  uint8_t device_id;
  uint16_t registry_version;
  uint32_t seq;
  uint32_t base_ms;
  uint8_t flags = 0;
};

// Bytes needed for a packet of `count` records of `type`.
constexpr size_t packet_size(size_t record_size, size_t count) { return kOverhead + record_size * count; }

// Encode one packet into `out`. The record type picks msg_type. Returns the packet size, or 0 if it
// doesn't fit in `out_size` or has more than 65535 bytes of payload.
size_t encode(const PacketInfo& info, const DataRecord* records, size_t count, uint8_t* out, size_t out_size);
size_t encode(const PacketInfo& info, const ConfigRecord* records, size_t count, uint8_t* out, size_t out_size);
size_t encode(const PacketInfo& info, const AckRecord* records, size_t count, uint8_t* out, size_t out_size);
size_t encode(const PacketInfo& info, const RawCanRecord* records, size_t count, uint8_t* out, size_t out_size);

// Why decode() rejected a packet. error_name() gives the code used in messaging/golden/invalid.json.
enum class Error : uint8_t {
  kOk,
  kTooShort,                  // fewer bytes than a header plus a CRC
  kBadMagic,
  kUnsupportedFormatVersion,
  kLengthMismatch,            // size is not header + payload_len + CRC
  kCrcMismatch,
  kRecordCountMismatch,       // record_count * record size != payload_len
  kNoRecordLayout,            // a payload on a type with no record layout (COMMAND, HEARTBEAT, unknown)
};
const char* error_name(Error error);

// Check a whole packet (in the order msgcodec.decode_packet does) and read its header. Only when
// this returns kOk may the records be read, with the reader for header.msg_type.
Error decode(const uint8_t* packet, size_t len, Header& header);

// Record `index` of a packet that decode() accepted.
DataRecord data_record(const uint8_t* packet, size_t index);
ConfigRecord config_record(const uint8_t* packet, size_t index);
AckRecord ack_record(const uint8_t* packet, size_t index);
RawCanRecord raw_can_record(const uint8_t* packet, size_t index);

// CRC-32 (IEEE, the same as zlib.crc32) of `len` bytes. Pass the previous result as `crc` to
// continue over more bytes. A packet's last 4 bytes are this over everything before them.
uint32_t crc32(const uint8_t* data, size_t len, uint32_t crc = 0);

}  // namespace hermes::packet
