#include <cstring>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "golden.h"
#include "packet.h"
#include "packetizer.h"

using hermes::CanFrame;
using hermes::Packetizer;
using hermes::Sample;
namespace pk = hermes::packet;

namespace {

float float_bits(uint32_t bits) {
  float f;
  std::memcpy(&f, &bits, sizeof f);
  return f;
}

std::string hex(const uint8_t* p, size_t n) {
  static const char* digits = "0123456789abcdef";
  std::string s;
  for (size_t i = 0; i < n; ++i) {
    s += digits[p[i] >> 4];
    s += digits[p[i] & 0xF];
  }
  return s;
}

// Collects what a Packetizer emits.
struct Packets {
  std::vector<std::vector<uint8_t>> all;
  void operator()(const uint8_t* p, size_t n) { all.emplace_back(p, p + n); }
  pk::Header header(size_t i) const {
    pk::Header h{};
    EXPECT_EQ(pk::decode(all[i].data(), all[i].size(), h), pk::Error::kOk);
    return h;
  }
};

Sample sample(uint32_t t_ms, uint16_t channel, float value = 1.0f) { return {t_ms, channel, value, 0}; }

Packetizer packetizer(size_t max_bytes = pk::kMaxPacketBytes) { return Packetizer(20, 1, max_bytes); }

// Runs every golden "packetize" case of one message type through `build`.
template <typename Item, typename FromJson>
void check_golden(const std::string& file, FromJson from_json) {
  const auto doc = golden::load(file);
  int checked = 0;
  for (const auto& c : doc["cases"]) {
    if (c["kind"] != "packetize") continue;
    SCOPED_TRACE(c["name"].get<std::string>());
    const auto& p = c["params"];
    Packetizer pz(p["device_id"], p["registry_version"]);
    ASSERT_TRUE(pz.set_max_packet_bytes(p["max_packet_bytes"]));
    pz.set_seq(p["start_seq"]);
    std::vector<Item> items;
    for (const auto& j : c["items"]) items.push_back(from_json(j));
    Packets out;
    EXPECT_EQ(pz.build(items.data(), items.size(), p["flags"], out), c["packets"].size());
    ASSERT_EQ(out.all.size(), c["packets"].size());
    for (size_t i = 0; i < out.all.size(); ++i) {
      EXPECT_EQ(hex(out.all[i].data(), out.all[i].size()), c["packets"][i]["hex"]) << "packet " << i;
    }
    ++checked;
  }
  EXPECT_GT(checked, 0);
}

}  // namespace

TEST(GoldenPacketize, Data) {
  check_golden<Sample>("data.json", [](const nlohmann::json& j) {
    return Sample{j["t_ms"], j["channel_id"], float_bits(golden::u32(j["value_bits"])), j["quality"]};
  });
}

TEST(GoldenPacketize, RawCan) {
  check_golden<CanFrame>("raw_can.json", [](const nlohmann::json& j) {
    uint32_t id = golden::u32(j["can_id"]);
    auto data = golden::bytes(j["data"]);
    EXPECT_EQ(data.size(), j["dlc"].get<size_t>());
    CanFrame f{j["t_ms"], id & ~pk::kCanExtended, (id & pk::kCanExtended) != 0, j["bus"], j["dlc"], {}};
    std::memcpy(f.data, data.data(), data.size());
    return f;
  });
}

TEST(Packetizer, NoItemsNoPackets) {
  auto pz = packetizer();
  Packets out;
  EXPECT_EQ(pz.build(static_cast<Sample*>(nullptr), 0, 0, out), 0u);
  EXPECT_TRUE(out.all.empty());
  EXPECT_EQ(pz.seq(), 0u);
}

TEST(Packetizer, BaseAndDtComeFromTheEarliestSample) {
  auto pz = packetizer();
  Sample items[] = {sample(1050, 2), sample(1000, 1), sample(1099, 3)};
  Packets out;
  ASSERT_EQ(pz.build(items, 3, 0, out), 1u);
  auto h = out.header(0);
  EXPECT_EQ(h.base_ms, 1000u);
  EXPECT_EQ(pk::data_record(out.all[0].data(), 0).dt_ms, 0);
  EXPECT_EQ(pk::data_record(out.all[0].data(), 1).dt_ms, 50);
  EXPECT_EQ(pk::data_record(out.all[0].data(), 2).dt_ms, 99);
  EXPECT_EQ(pk::data_record(out.all[0].data(), 2).channel_id, 3);
}

TEST(Packetizer, SeqCountsPacketsAcrossCalls) {
  auto pz = packetizer();
  std::vector<Sample> items(131, sample(5, 1));  // one more than fits in 1200 bytes
  Packets out;
  EXPECT_EQ(pz.build(items.data(), items.size(), 0, out), 2u);
  EXPECT_EQ(pz.build(items.data(), 1, pk::kFlagBackfill, out), 1u);
  ASSERT_EQ(out.all.size(), 3u);
  EXPECT_EQ(out.header(0).seq, 0u);
  EXPECT_EQ(out.header(0).record_count, 130);
  EXPECT_EQ(out.all[0].size(), 1194u);
  EXPECT_EQ(out.header(1).seq, 1u);
  EXPECT_EQ(out.header(1).record_count, 1);
  EXPECT_EQ(out.header(2).seq, 2u);
  EXPECT_EQ(out.header(2).flags, pk::kFlagBackfill);
  EXPECT_EQ(pz.seq(), 3u);
}

TEST(Packetizer, StartsANewPacketWhenDtWouldOverflow) {
  auto pz = packetizer();
  Sample items[] = {sample(0, 1), sample(65535, 2), sample(65536, 3)};
  Packets out;
  ASSERT_EQ(pz.build(items, 3, 0, out), 2u);
  EXPECT_EQ(out.header(0).record_count, 2);
  EXPECT_EQ(pk::data_record(out.all[0].data(), 1).dt_ms, 65535);
  EXPECT_EQ(out.header(1).base_ms, 65536u);
}

TEST(Packetizer, SortsAcrossTheClockWrap) {
  auto pz = packetizer();
  Sample items[] = {sample(5, 2), sample(0xFFFFFFF0u, 1)};  // 5 ms is 21 ms after 0xFFFFFFF0
  Packets out;
  ASSERT_EQ(pz.build(items, 2, 0, out), 1u);
  EXPECT_EQ(out.header(0).base_ms, 0xFFFFFFF0u);
  EXPECT_EQ(pk::data_record(out.all[0].data(), 0).channel_id, 1);
  EXPECT_EQ(pk::data_record(out.all[0].data(), 1).dt_ms, 21);
}

TEST(Packetizer, MaxPacketBytesLimits) {
  auto pz = packetizer();
  EXPECT_FALSE(pz.set_max_packet_bytes(39));    // one RAW_CAN record needs 40
  EXPECT_FALSE(pz.set_max_packet_bytes(1401));  // larger than the buffers
  EXPECT_EQ(pz.max_packet_bytes(), 1200u);
  EXPECT_TRUE(pz.set_max_packet_bytes(1400));
  std::vector<Sample> items(200, sample(5, 1));
  Packets out;
  pz.build(items.data(), items.size(), 0, out);
  EXPECT_EQ(out.header(0).record_count, 152);  // (1400 - 24) / 9
  EXPECT_LE(out.all[0].size(), 1400u);
}

TEST(Packetizer, RawCanBytesPastDlcAreZero) {
  auto pz = packetizer();
  CanFrame full{1000, 0x640, false, 0, 8, {0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA}};
  CanFrame f{1000, 0x1ABCDEF, true, 1, 3, {1, 2, 3, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE}};
  Packets out;
  ASSERT_EQ(pz.build(&full, 1, 0, out), 1u);  // leaves 0xAA in the packetizer's record buffer
  ASSERT_EQ(pz.build(&f, 1, 0, out), 1u);
  auto r = pk::raw_can_record(out.all[1].data(), 0);
  EXPECT_EQ(r.can_id, 0x1ABCDEFu | pk::kCanExtended);
  EXPECT_EQ(r.bus, 1);
  EXPECT_EQ(r.dlc, 3);
  const uint8_t want[8] = {1, 2, 3, 0, 0, 0, 0, 0};
  EXPECT_EQ(std::memcmp(r.data, want, 8), 0);
}

TEST(Packetizer, RawCanSplitsAt73PerPacket) {
  auto pz = packetizer();
  std::vector<CanFrame> frames(150, CanFrame{1000, 0x640, false, 0, 8, {}});
  Packets out;
  ASSERT_EQ(pz.build(frames.data(), frames.size(), 0, out), 3u);
  EXPECT_EQ(out.header(0).record_count, 73);  // (1200 - 24) / 16
  EXPECT_EQ(out.header(2).record_count, 4);
  EXPECT_EQ(out.header(0).msg_type, pk::MsgType::kRawCan);
}
