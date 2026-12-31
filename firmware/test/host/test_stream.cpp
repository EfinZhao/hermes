#include <vector>

#include <gtest/gtest.h>

#include "packet.h"
#include "stream.h"

using hermes::Packetizer;
using hermes::Sample;
using hermes::SampleStream;
using hermes::StreamKind;
namespace pk = hermes::packet;

namespace {

struct Packets {
  std::vector<std::vector<uint8_t>> all;
  void operator()(const uint8_t* p, size_t n) { all.emplace_back(p, p + n); }
};

// From registry_gen.h: 1 test.counter (priority 1), 2 test.sine (priority 2, live_decimate 10),
// 100 engine.speed_rpm (priority 0). All three are live and logged.
constexpr uint16_t kCounter = 1, kSine = 2, kRpm = 100;

}  // namespace

TEST(SampleStream, LiveThinsPriority2ChannelsLikeFakeCar) {
  Packetizer pz(20, 2);
  Sample buf[64];
  SampleStream live(StreamKind::kLive, pz, buf, 64);
  std::vector<bool> kept;
  for (uint32_t i = 0; i < 25; ++i) kept.push_back(live.add({i, kSine, 0.5f, 0}));
  for (uint32_t i = 0; i < 25; ++i) EXPECT_EQ(kept[i], i % 10 == 0) << i;  // samples 0, 10, 20
  EXPECT_EQ(live.size(), 3u);
  EXPECT_EQ(live.stats().thinned, 22u);
  EXPECT_TRUE(live.add({100, kCounter, 1.0f, 0}));  // priority 1: every sample
  EXPECT_TRUE(live.add({101, kCounter, 2.0f, 0}));
  EXPECT_TRUE(live.add({100, kRpm, 8000.0f, 0}));
}

TEST(SampleStream, LogKeepsEverySample) {
  Packetizer pz(20, 2);
  Sample buf[64];
  SampleStream log(StreamKind::kLog, pz, buf, 64);
  for (uint32_t i = 0; i < 25; ++i) EXPECT_TRUE(log.add({i, kSine, 0.5f, 0}));
  EXPECT_EQ(log.stats().thinned, 0u);
}

TEST(SampleStream, DropsChannelsNotInTheRegistry) {
  Packetizer pz(20, 2);
  Sample buf[4];
  SampleStream live(StreamKind::kLive, pz, buf, 4);
  EXPECT_FALSE(live.add({0, 9999, 1.0f, 0}));
  EXPECT_EQ(live.stats().thinned, 1u);
}

TEST(SampleStream, FullWindowCountsOverflow) {
  Packetizer pz(20, 2);
  Sample buf[2];
  SampleStream live(StreamKind::kLive, pz, buf, 2);
  EXPECT_TRUE(live.add({0, kCounter, 1.0f, 0}));
  EXPECT_TRUE(live.add({1, kCounter, 1.0f, 0}));
  EXPECT_FALSE(live.add({2, kCounter, 1.0f, 0}));
  EXPECT_EQ(live.stats().overflow, 1u);
}

TEST(SampleStream, FlushBuildsOnePacketPerWindowAndEmpties) {
  Packetizer pz(20, 2);
  Sample buf[16];
  SampleStream live(StreamKind::kLive, pz, buf, 16);
  Packets out;
  EXPECT_EQ(live.flush(0, out), 0u);  // an empty window sends nothing
  live.add({1050, kRpm, 8000.0f, 0});
  live.add({1000, kCounter, 7.0f, 0});
  EXPECT_EQ(live.flush(0, out), 1u);
  EXPECT_EQ(live.size(), 0u);
  live.add({1100, kCounter, 8.0f, 0});
  EXPECT_EQ(live.flush(0, out), 1u);
  ASSERT_EQ(out.all.size(), 2u);
  pk::Header h{};
  ASSERT_EQ(pk::decode(out.all[0].data(), out.all[0].size(), h), pk::Error::kOk);
  EXPECT_EQ(h.seq, 0u);
  EXPECT_EQ(h.base_ms, 1000u);
  EXPECT_EQ(h.registry_version, 2);
  EXPECT_EQ(h.record_count, 2);
  ASSERT_EQ(pk::decode(out.all[1].data(), out.all[1].size(), h), pk::Error::kOk);
  EXPECT_EQ(h.seq, 1u);
  EXPECT_EQ(live.stats().packets, 2u);
}

TEST(SampleStream, EachKindFollowsItsOwnFlag) {
  using registry::Source;
  const registry::Channel channels[] = {
      {10, Source::kCan, 1, true, false, 1, 10.0f, 0.0f, 1.0f},   // live only
      {11, Source::kCan, 1, false, true, 1, 10.0f, 0.0f, 1.0f},   // log only
      {12, Source::kCan, 1, true, true, 5, 10.0f, 0.0f, 1.0f},    // live_decimate set, but priority 1: not thinned
  };
  Packetizer pz(20, 2);
  Sample buf[16];
  SampleStream live(StreamKind::kLive, pz, buf, 16, channels, 3);
  SampleStream log(StreamKind::kLog, pz, buf, 16, channels, 3);
  EXPECT_TRUE(live.add({0, 10, 0.0f, 0}));
  EXPECT_FALSE(live.add({0, 11, 0.0f, 0}));
  EXPECT_FALSE(log.add({0, 10, 0.0f, 0}));
  EXPECT_TRUE(log.add({0, 11, 0.0f, 0}));
  for (int i = 0; i < 5; ++i) EXPECT_TRUE(live.add({0, 12, 0.0f, 0})) << i;
}
