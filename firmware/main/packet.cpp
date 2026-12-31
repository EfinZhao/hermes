#include "packet.h"

#include <array>
#include <cstring>

namespace hermes::packet {
namespace {

// Little-endian reads and writes, one byte at a time: correct on any CPU and at any alignment.
void put16(uint8_t* p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v);
  p[1] = static_cast<uint8_t>(v >> 8);
}

void put32(uint8_t* p, uint32_t v) {
  for (int i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(v >> (8 * i));
}

uint16_t get16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }

uint32_t get32(const uint8_t* p) {
  return uint32_t{p[0]} | (uint32_t{p[1]} << 8) | (uint32_t{p[2]} << 16) | (uint32_t{p[3]} << 24);
}

// Floats travel as their exact bit pattern (NaN and -0.0 included), so copy the bits, don't convert.
void put_float(uint8_t* p, float v) {
  uint32_t bits;
  std::memcpy(&bits, &v, sizeof bits);
  put32(p, bits);
}

float get_float(const uint8_t* p) {
  uint32_t bits = get32(p);
  float v;
  std::memcpy(&v, &bits, sizeof v);
  return v;
}

// One function per record layout, so the encode overloads and the readers below share the offsets.
void put_record(uint8_t* p, const DataRecord& r) {
  put16(p, r.channel_id);
  put16(p + 2, r.dt_ms);
  put_float(p + 4, r.value);
  p[8] = r.quality;
}

void put_record(uint8_t* p, const ConfigRecord& r) {
  put16(p, r.param_id);
  put_float(p + 2, r.value);
}

void put_record(uint8_t* p, const AckRecord& r) {
  put32(p, r.acked_seq);
  p[4] = r.status;
}

void put_record(uint8_t* p, const RawCanRecord& r) {
  put16(p, r.dt_ms);
  put32(p + 2, r.can_id);
  p[6] = r.bus;
  p[7] = r.dlc;
  std::memcpy(p + 8, r.data, 8);
}

template <typename Record>
size_t encode_records(MsgType type, size_t rec_size, const PacketInfo& info, const Record* records, size_t count,
                      uint8_t* out, size_t out_size) {
  if (count > 0xFFFF) return 0;  // checked first so the multiplication can't overflow
  size_t payload_len = rec_size * count;
  size_t total = kOverhead + payload_len;
  if (payload_len > 0xFFFF || out == nullptr || total > out_size) return 0;

  put16(out, kMagic);
  out[2] = kFormatVersion;
  out[3] = static_cast<uint8_t>(type);
  out[4] = info.device_id;
  out[5] = info.flags;
  put16(out + 6, info.registry_version);
  put32(out + 8, info.seq);
  put32(out + 12, info.base_ms);
  put16(out + 16, static_cast<uint16_t>(count));
  put16(out + 18, static_cast<uint16_t>(payload_len));
  for (size_t i = 0; i < count; ++i) put_record(out + kHeaderSize + i * rec_size, records[i]);
  put32(out + kHeaderSize + payload_len, crc32(out, kHeaderSize + payload_len));
  return total;
}

// Lookup table for the reflected IEEE polynomial 0xEDB88320, built at compile time: one table
// read per byte instead of eight shift-and-xor steps.
constexpr std::array<uint32_t, 256> make_crc_table() {
  std::array<uint32_t, 256> table{};
  for (uint32_t i = 0; i < 256; ++i) {
    uint32_t c = i;
    for (int bit = 0; bit < 8; ++bit) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    table[i] = c;
  }
  return table;
}

constexpr auto kCrcTable = make_crc_table();

}  // namespace

size_t record_size(MsgType type) {
  switch (type) {
    case MsgType::kData: return kDataRecordSize;
    case MsgType::kConfig: return kConfigRecordSize;
    case MsgType::kAck: return kAckRecordSize;
    case MsgType::kRawCan: return kRawCanRecordSize;
    default: return 0;
  }
}

size_t encode(const PacketInfo& info, const DataRecord* records, size_t count, uint8_t* out, size_t out_size) {
  return encode_records(MsgType::kData, kDataRecordSize, info, records, count, out, out_size);
}

size_t encode(const PacketInfo& info, const ConfigRecord* records, size_t count, uint8_t* out, size_t out_size) {
  return encode_records(MsgType::kConfig, kConfigRecordSize, info, records, count, out, out_size);
}

size_t encode(const PacketInfo& info, const AckRecord* records, size_t count, uint8_t* out, size_t out_size) {
  return encode_records(MsgType::kAck, kAckRecordSize, info, records, count, out, out_size);
}

size_t encode(const PacketInfo& info, const RawCanRecord* records, size_t count, uint8_t* out, size_t out_size) {
  return encode_records(MsgType::kRawCan, kRawCanRecordSize, info, records, count, out, out_size);
}

const char* error_name(Error error) {
  switch (error) {
    case Error::kOk: return "ok";
    case Error::kTooShort: return "too_short";
    case Error::kBadMagic: return "bad_magic";
    case Error::kUnsupportedFormatVersion: return "unsupported_format_version";
    case Error::kLengthMismatch: return "length_mismatch";
    case Error::kCrcMismatch: return "crc_mismatch";
    case Error::kRecordCountMismatch: return "record_count_mismatch";
    case Error::kNoRecordLayout: return "no_record_layout";
  }
  return "unknown";
}

Error decode(const uint8_t* packet, size_t len, Header& header) {
  if (packet == nullptr || len < kOverhead) return Error::kTooShort;
  if (get16(packet) != kMagic) return Error::kBadMagic;
  if (packet[2] != kFormatVersion) return Error::kUnsupportedFormatVersion;
  uint16_t payload_len = get16(packet + 18);
  if (len != kOverhead + payload_len) return Error::kLengthMismatch;
  if (get32(packet + kHeaderSize + payload_len) != crc32(packet, kHeaderSize + payload_len)) return Error::kCrcMismatch;

  auto type = static_cast<MsgType>(packet[3]);
  uint16_t count = get16(packet + 16);
  size_t size = record_size(type);
  if (size != 0 && size * count != payload_len) return Error::kRecordCountMismatch;
  if (size == 0 && payload_len != 0) return Error::kNoRecordLayout;

  header = {type, packet[4], packet[5], get16(packet + 6), get32(packet + 8), get32(packet + 12), count, payload_len};
  return Error::kOk;
}

DataRecord data_record(const uint8_t* packet, size_t index) {
  const uint8_t* p = packet + kHeaderSize + index * kDataRecordSize;
  return {get16(p), get16(p + 2), get_float(p + 4), p[8]};
}

ConfigRecord config_record(const uint8_t* packet, size_t index) {
  const uint8_t* p = packet + kHeaderSize + index * kConfigRecordSize;
  return {get16(p), get_float(p + 2)};
}

AckRecord ack_record(const uint8_t* packet, size_t index) {
  const uint8_t* p = packet + kHeaderSize + index * kAckRecordSize;
  return {get32(p), p[4]};
}

RawCanRecord raw_can_record(const uint8_t* packet, size_t index) {
  const uint8_t* p = packet + kHeaderSize + index * kRawCanRecordSize;
  RawCanRecord r{get16(p), get32(p + 2), p[6], p[7], {}};
  std::memcpy(r.data, p + 8, 8);
  return r;
}

uint32_t crc32(const uint8_t* data, size_t len, uint32_t crc) {
  crc = ~crc;
  for (size_t i = 0; i < len; ++i) crc = kCrcTable[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
  return ~crc;
}

}  // namespace hermes::packet
