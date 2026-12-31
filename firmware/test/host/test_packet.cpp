#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "golden.h"
#include "packet.h"

namespace pk = hermes::packet;
using nlohmann::json;

namespace {

float float_bits(uint32_t bits) {
  float f;
  std::memcpy(&f, &bits, sizeof f);
  return f;
}

uint32_t bits_of(float f) {
  uint32_t bits;
  std::memcpy(&bits, &f, sizeof bits);
  return bits;
}

// Golden JSON record -> C++ record, and C++ record vs golden JSON record.
pk::DataRecord from_json(const json& j, pk::DataRecord*) {
  return {j["channel_id"], j["dt_ms"], float_bits(golden::u32(j["value_bits"])), j["quality"]};
}
pk::ConfigRecord from_json(const json& j, pk::ConfigRecord*) {
  return {j["param_id"], float_bits(golden::u32(j["value_bits"]))};
}
pk::AckRecord from_json(const json& j, pk::AckRecord*) { return {j["acked_seq"], j["status"]}; }
pk::RawCanRecord from_json(const json& j, pk::RawCanRecord*) {
  pk::RawCanRecord r{j["dt_ms"], golden::u32(j["can_id"]), j["bus"], j["dlc"], {}};
  auto data = golden::bytes(j["data"]);
  EXPECT_EQ(data.size(), 8u);
  std::memcpy(r.data, data.data(), 8);
  return r;
}

void expect_record(const pk::DataRecord& r, const json& j) {
  EXPECT_EQ(r.channel_id, j["channel_id"]);
  EXPECT_EQ(r.dt_ms, j["dt_ms"]);
  EXPECT_EQ(bits_of(r.value), golden::u32(j["value_bits"]));
  EXPECT_EQ(r.quality, j["quality"]);
}
void expect_record(const pk::ConfigRecord& r, const json& j) {
  EXPECT_EQ(r.param_id, j["param_id"]);
  EXPECT_EQ(bits_of(r.value), golden::u32(j["value_bits"]));
}
void expect_record(const pk::AckRecord& r, const json& j) {
  EXPECT_EQ(r.acked_seq, j["acked_seq"]);
  EXPECT_EQ(r.status, j["status"]);
}
void expect_record(const pk::RawCanRecord& r, const json& j) {
  EXPECT_EQ(r.dt_ms, j["dt_ms"]);
  EXPECT_EQ(r.can_id, golden::u32(j["can_id"]));
  EXPECT_EQ((r.can_id & pk::kCanExtended) != 0, j["extended"].get<bool>());
  EXPECT_EQ(r.bus, j["bus"]);
  EXPECT_EQ(r.dlc, j["dlc"]);
  EXPECT_EQ(std::vector<uint8_t>(r.data, r.data + 8), golden::bytes(j["data"]));
}

pk::DataRecord read_record(const uint8_t* p, size_t i, pk::DataRecord*) { return pk::data_record(p, i); }
pk::ConfigRecord read_record(const uint8_t* p, size_t i, pk::ConfigRecord*) { return pk::config_record(p, i); }
pk::AckRecord read_record(const uint8_t* p, size_t i, pk::AckRecord*) { return pk::ack_record(p, i); }
pk::RawCanRecord read_record(const uint8_t* p, size_t i, pk::RawCanRecord*) { return pk::raw_can_record(p, i); }

std::string hex(const uint8_t* p, size_t n) {
  static const char* digits = "0123456789abcdef";
  std::string s;
  for (size_t i = 0; i < n; ++i) {
    s += digits[p[i] >> 4];
    s += digits[p[i] & 0xF];
  }
  return s;
}

// Every "encode" case must give exactly the golden bytes.
template <typename Record>
void check_encode(const std::string& file) {
  int checked = 0;
  const auto doc = golden::load(file);  // kept alive: a range-for over load(file)["cases"] would dangle
  for (const auto& c : doc["cases"]) {
    if (c["kind"] != "encode") continue;
    SCOPED_TRACE(c["name"].get<std::string>());
    std::vector<Record> records;
    for (const auto& r : c["records"]) records.push_back(from_json(r, static_cast<Record*>(nullptr)));
    const auto& p = c["params"];
    pk::PacketInfo info{p["device_id"], p["registry_version"], p["seq"], p["base_ms"], p["flags"]};
    uint8_t out[pk::kMaxPacketBytes];
    size_t n = pk::encode(info, records.data(), records.size(), out, sizeof out);
    EXPECT_EQ(n, c["packets"][0]["size"]);
    EXPECT_EQ(hex(out, n), c["packets"][0]["hex"]);
    ++checked;
  }
  EXPECT_GT(checked, 0);
}

// Every golden packet (encode and packetize cases) must decode to its header and records.
template <typename Record>
void check_decode(const std::string& file, pk::MsgType type) {
  int checked = 0;
  const auto doc = golden::load(file);  // kept alive: a range-for over load(file)["cases"] would dangle
  for (const auto& c : doc["cases"]) {
    for (const auto& gp : c["packets"]) {
      SCOPED_TRACE(c["name"].get<std::string>());
      auto bytes = golden::bytes(gp["hex"]);
      pk::Header h{};
      ASSERT_EQ(pk::decode(bytes.data(), bytes.size(), h), pk::Error::kOk);
      const auto& gh = gp["header"];
      EXPECT_EQ(h.msg_type, type);
      EXPECT_EQ(static_cast<int>(h.msg_type), gh["msg_type"]);
      EXPECT_EQ(h.device_id, gh["device_id"]);
      EXPECT_EQ(h.flags, gh["flags"]);
      EXPECT_EQ(h.registry_version, gh["registry_version"]);
      EXPECT_EQ(h.seq, gh["seq"]);
      EXPECT_EQ(h.base_ms, gh["base_ms"]);
      EXPECT_EQ(h.record_count, gh["record_count"]);
      EXPECT_EQ(h.payload_len, gh["payload_len"]);
      ASSERT_EQ(gp["records"].size(), h.record_count);
      for (size_t i = 0; i < h.record_count; ++i) {
        expect_record(read_record(bytes.data(), i, static_cast<Record*>(nullptr)), gp["records"][i]);
      }
      ++checked;
    }
  }
  EXPECT_GT(checked, 0);
}

pk::PacketInfo info() { return {20, 1, 0, 1000}; }

}  // namespace

TEST(Crc32, GoldenVectors) {
  auto cases = golden::load("crc32.json")["cases"];
  ASSERT_FALSE(cases.empty());
  for (const auto& c : cases) {
    auto in = golden::bytes(c["input_hex"]);
    EXPECT_EQ(pk::crc32(in.data(), in.size()), golden::u32(c["crc32"])) << c["name"];
  }
}

TEST(Crc32, CheckValue) {
  const char* s = "123456789";
  EXPECT_EQ(pk::crc32(reinterpret_cast<const uint8_t*>(s), std::strlen(s)), 0xCBF43926u);
}

TEST(Crc32, ContinuesAcrossCalls) {
  const auto* s = reinterpret_cast<const uint8_t*>("123456789");
  EXPECT_EQ(pk::crc32(s + 4, 5, pk::crc32(s, 4)), 0xCBF43926u);
}

TEST(GoldenEncode, Data) { check_encode<pk::DataRecord>("data.json"); }
TEST(GoldenEncode, RawCan) { check_encode<pk::RawCanRecord>("raw_can.json"); }
TEST(GoldenEncode, Config) { check_encode<pk::ConfigRecord>("config.json"); }
TEST(GoldenEncode, Ack) { check_encode<pk::AckRecord>("ack.json"); }

TEST(GoldenDecode, Data) { check_decode<pk::DataRecord>("data.json", pk::MsgType::kData); }
TEST(GoldenDecode, RawCan) { check_decode<pk::RawCanRecord>("raw_can.json", pk::MsgType::kRawCan); }
TEST(GoldenDecode, Config) { check_decode<pk::ConfigRecord>("config.json", pk::MsgType::kConfig); }
TEST(GoldenDecode, Ack) { check_decode<pk::AckRecord>("ack.json", pk::MsgType::kAck); }

TEST(GoldenDecode, InvalidPacketsRejectedWithTheirReason) {
  auto cases = golden::load("invalid.json")["cases"];
  ASSERT_FALSE(cases.empty());
  for (const auto& c : cases) {
    auto bytes = golden::bytes(c["hex"]);
    pk::Header h{};
    EXPECT_STREQ(pk::error_name(pk::decode(bytes.data(), bytes.size(), h)), c["error"].get<std::string>().c_str())
        << c["name"];
  }
}

TEST(Encode, ReturnsZeroWhenTheBufferIsTooSmall) {
  pk::DataRecord r{100, 0, 1.0f, 0};
  uint8_t out[pk::packet_size(pk::kDataRecordSize, 1)];
  EXPECT_EQ(pk::encode(info(), &r, 1, out, sizeof out - 1), 0u);
  EXPECT_EQ(pk::encode(info(), &r, 1, out, sizeof out), sizeof out);
  EXPECT_EQ(pk::encode(info(), &r, 1, nullptr, 100), 0u);
}

TEST(Encode, FullPacketIs130DataRecords) {
  std::vector<pk::DataRecord> records(130, pk::DataRecord{1, 0, 0.0f, 0});
  uint8_t out[pk::kMaxPacketBytes];
  EXPECT_EQ(pk::encode(info(), records.data(), 130, out, sizeof out), 1194u);
  records.push_back(records[0]);
  EXPECT_EQ(pk::encode(info(), records.data(), 131, out, sizeof out), 0u);
}

TEST(Encode, RejectsMoreThan65535BytesOfPayload) {
  std::vector<pk::AckRecord> records(13108);  // 13108 * 5 = 65540 bytes
  std::vector<uint8_t> out(70000);
  EXPECT_EQ(pk::encode(info(), records.data(), records.size(), out.data(), out.size()), 0u);
  EXPECT_EQ(pk::encode(info(), records.data(), 13107, out.data(), out.size()), pk::packet_size(5, 13107));
}

TEST(Encode, RejectsACountWhoseSizeWrapsAround) {
  pk::DataRecord r{1, 0, 1.0f, 0};
  size_t count = SIZE_MAX / pk::kDataRecordSize + 1;  // count * 9 wraps to a tiny number
  uint8_t out[64];
  EXPECT_EQ(pk::encode(info(), &r, count, out, sizeof out), 0u);
}

TEST(Encode, EmptyPacketDecodes) {
  uint8_t out[pk::kOverhead];
  ASSERT_EQ(pk::encode(info(), static_cast<const pk::DataRecord*>(nullptr), 0, out, sizeof out), pk::kOverhead);
  pk::Header h{};
  EXPECT_EQ(pk::decode(out, sizeof out, h), pk::Error::kOk);
  EXPECT_EQ(h.record_count, 0);
}

TEST(RoundTrip, KeepsExactFloatBits) {
  const float values[] = {std::numeric_limits<float>::quiet_NaN(), -0.0f, std::numeric_limits<float>::infinity(),
                          std::numeric_limits<float>::denorm_min(), float_bits(0x7FC00001)};  // NaN with a payload
  for (float v : values) {
    pk::DataRecord r{1, 2, v, pk::kQualityInvalid};
    uint8_t out[64];
    size_t n = pk::encode(info(), &r, 1, out, sizeof out);
    pk::Header h{};
    ASSERT_EQ(pk::decode(out, n, h), pk::Error::kOk);
    EXPECT_EQ(bits_of(pk::data_record(out, 0).value), bits_of(v));
  }
}

TEST(RoundTrip, HeaderFieldsAtTheirLimits) {
  pk::PacketInfo big{255, 65535, 4294967295u, 4294967295u, pk::kFlagBackfill};
  pk::AckRecord r{4294967295u, 255};
  uint8_t out[64];
  size_t n = pk::encode(big, &r, 1, out, sizeof out);
  pk::Header h{};
  ASSERT_EQ(pk::decode(out, n, h), pk::Error::kOk);
  EXPECT_EQ(h.msg_type, pk::MsgType::kAck);
  EXPECT_EQ(h.device_id, 255);
  EXPECT_EQ(h.flags, pk::kFlagBackfill);
  EXPECT_EQ(h.registry_version, 65535);
  EXPECT_EQ(h.seq, 4294967295u);
  EXPECT_EQ(h.base_ms, 4294967295u);
  EXPECT_EQ(pk::ack_record(out, 0).acked_seq, 4294967295u);
  EXPECT_EQ(pk::ack_record(out, 0).status, 255);
}

// Rewrites msg_type (and the CRC to match), to build packets the encoder never makes.
std::vector<uint8_t> with_type(std::vector<uint8_t> p, uint8_t type) {
  p[3] = type;
  uint32_t crc = pk::crc32(p.data(), p.size() - 4);
  for (int i = 0; i < 4; ++i) p[p.size() - 4 + i] = static_cast<uint8_t>(crc >> (8 * i));
  return p;
}

TEST(Decode, TypesWithoutARecordLayout) {
  pk::DataRecord r{1, 0, 1.0f, 0};
  std::vector<uint8_t> one(pk::packet_size(pk::kDataRecordSize, 1));
  pk::encode(info(), &r, 1, one.data(), one.size());
  std::vector<uint8_t> empty(pk::kOverhead);
  pk::encode(info(), &r, 0, empty.data(), empty.size());
  pk::Header h{};
  for (uint8_t type : {2, 4, 99}) {  // COMMAND, HEARTBEAT, unknown
    auto p = with_type(one, type);
    EXPECT_EQ(pk::decode(p.data(), p.size(), h), pk::Error::kNoRecordLayout) << int{type};
    // Same as msgcodec: with no payload the packet is well formed; rejecting the type is up to the caller.
    p = with_type(empty, type);
    EXPECT_EQ(pk::decode(p.data(), p.size(), h), pk::Error::kOk) << int{type};
    EXPECT_EQ(static_cast<int>(h.msg_type), type);
  }
}

TEST(Decode, LeavesTheHeaderAloneOnError) {
  pk::Header h{};
  h.seq = 1234;
  uint8_t junk[pk::kOverhead] = {};
  EXPECT_EQ(pk::decode(junk, sizeof junk, h), pk::Error::kBadMagic);
  EXPECT_EQ(pk::decode(nullptr, 0, h), pk::Error::kTooShort);
  EXPECT_EQ(h.seq, 1234u);
}

TEST(Decode, RecordSizes) {
  EXPECT_EQ(pk::record_size(pk::MsgType::kData), 9u);
  EXPECT_EQ(pk::record_size(pk::MsgType::kConfig), 6u);
  EXPECT_EQ(pk::record_size(pk::MsgType::kAck), 5u);
  EXPECT_EQ(pk::record_size(pk::MsgType::kRawCan), 16u);
  EXPECT_EQ(pk::record_size(pk::MsgType::kCommand), 0u);
  EXPECT_EQ(pk::record_size(pk::MsgType::kHeartbeat), 0u);
}
