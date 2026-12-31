#include <algorithm>
#include <string>

#include <gtest/gtest.h>

#include "golden.h"
#include "packet.h"
#include "sources/sim_can_source.h"
#include "translator.h"

using hermes::CanFrame;
using hermes::encode_signal;
using hermes::Extract;
using hermes::Sample;
using hermes::SimCanSource;
using hermes::Translator;

TEST(EncodeSignal, IsTheInverseOfExtractOnEveryGoldenLayout) {
  const auto doc = golden::load("can_extract.json");
  int checked = 0;
  for (const auto& c : doc["cases"]) {
    if (c["kind"] != "extract" || c["result"].contains("error")) continue;
    const auto& j = c["signal"];
    if (j["length"].get<int>() > 52) continue;  // a double can't hold every raw value of a longer field
    SCOPED_TRACE(c["name"].get<std::string>());
    registry::CanSignal s{1, 0x100, false, 0, j["start_bit"], j["length"], j["byte_order"] == "big_endian",
                          j["signed"], j["scale"], j["offset"], false, 0, 0, 0};
    if (c.contains("mux")) s = {1, 0x100, false, 0, s.start_bit, s.length, s.big_endian, s.is_signed, s.scale,
                                s.offset, true, c["mux"]["start_bit"], c["mux"]["length"], c["mux"]["value"]};
    uint8_t data[8] = {};
    encode_signal(data, s, c["result"]["value"].get<double>());
    double back = 0;
    ASSERT_EQ(hermes::extract_signal(data, 8, s, back), Extract::kOk);
    EXPECT_EQ(back, c["result"]["value"].get<double>());
    ++checked;
  }
  EXPECT_GT(checked, 100);
}

TEST(EncodeSignal, LimitsToWhatTheFieldHolds) {
  registry::CanSignal s{1, 0x100, false, 0, 0, 8, false, true, 1.0, 0.0, false, 0, 0, 0};  // signed byte
  uint8_t data[8] = {};
  encode_signal(data, s, 1000.0);
  EXPECT_EQ(data[0], 0x7F);
  encode_signal(data, s, -1000.0);
  EXPECT_EQ(data[0], 0x80);
}

TEST(EncodeSignal, LeavesOtherBitsAlone) {
  registry::CanSignal s{1, 0x100, false, 0, 7, 4, true, false, 1.0, 0.0, false, 0, 0, 0};  // top nibble, Motorola
  uint8_t data[8] = {0x0F, 0xAA};
  encode_signal(data, s, 0x5);
  EXPECT_EQ(data[0], 0x5F);
  EXPECT_EQ(data[1], 0xAA);
}

// The registry's demo channels sit in three frames: 0x640, 0x648, 0x649, all at 10 Hz.
TEST(SimCanSource, SendsEachRegistryFrameAtItsRate) {
  SimCanSource sim;
  EXPECT_EQ(sim.num_frames(), 3u);
  CanFrame out[8];
  EXPECT_EQ(sim.poll(5000, out, 8), 3u);
  EXPECT_EQ(out[0].t_ms, 5000u);
  EXPECT_EQ(sim.poll(5050, out, 8), 0u);
  EXPECT_EQ(sim.poll(5100, out, 8), 3u);
  EXPECT_EQ(sim.poll(5199, out, 8), 0u);
  EXPECT_EQ(sim.poll(5200, out, 8), 3u);
}

TEST(SimCanSource, FramesLeftOverGoOutNextCall) {
  SimCanSource sim;
  CanFrame out[8];
  EXPECT_EQ(sim.poll(0, out, 2), 2u);
  EXPECT_EQ(sim.poll(0, out, 8), 1u);
  EXPECT_EQ(sim.poll(0, out, 8), 0u);
}

TEST(SimCanSource, FallingBehindSkipsInsteadOfBursting) {
  SimCanSource sim;
  CanFrame out[8];
  sim.poll(0, out, 8);
  EXPECT_EQ(sim.poll(10000, out, 8), 3u);  // 100 periods late: one frame each, not 100
  EXPECT_EQ(sim.poll(10050, out, 8), 0u);
  EXPECT_EQ(sim.poll(10100, out, 8), 3u);
}

TEST(SimCanSource, TranslatedValuesMoveAndStayInRange) {
  SimCanSource sim;
  Translator tr;
  CanFrame frames[8];
  Sample samples[16];
  float lo_rpm = 1e9f, hi_rpm = -1e9f;
  for (uint32_t t = 0; t <= 10000; t += 100) {  // one whole wave period
    size_t nf = sim.poll(t, frames, 8);
    for (size_t i = 0; i < nf; ++i) {
      size_t ns = tr.translate(frames[i], samples, 16);
      for (size_t k = 0; k < ns; ++k) {
        EXPECT_EQ(samples[k].quality, 0) << samples[k].channel_id;
        if (samples[k].channel_id == 100) {
          lo_rpm = std::min(lo_rpm, samples[k].value);
          hi_rpm = std::max(hi_rpm, samples[k].value);
        }
      }
    }
  }
  EXPECT_EQ(tr.stats().unknown, 0u);
  EXPECT_EQ(tr.stats().samples, 101u * 6);  // 6 CAN channels, 101 polls
  EXPECT_GE(lo_rpm, 16000 * 0.2f - 1);  // the wave spans 20% to 80% of 0-16000 rpm
  EXPECT_LE(hi_rpm, 16000 * 0.8f + 1);
  EXPECT_GT(hi_rpm - lo_rpm, 16000 * 0.5f);
}

TEST(SimCanSource, ASharedFrameGoesAtItsFastestChannelsRate) {
  const registry::Channel channels[] = {
      {500, registry::Source::kCan, 1, true, true, 1, 10.0f, 0.0f, 1000.0f},
      {501, registry::Source::kCan, 1, true, true, 1, 50.0f, 0.0f, 1000.0f},
  };
  const registry::CanSignal signals[] = {
      {500, 0x10, false, 0, 0, 8, false, false, 1.0, 0.0, false, 0, 0, 0},
      {501, 0x10, false, 0, 8, 8, false, false, 1.0, 0.0, false, 0, 0, 0},
  };
  SimCanSource sim(signals, 2, channels, 2);
  ASSERT_EQ(sim.num_frames(), 1u);
  CanFrame out[2];
  EXPECT_EQ(sim.poll(0, out, 2), 1u);
  EXPECT_EQ(sim.poll(20, out, 2), 1u);
}

TEST(SimCanSource, OneFramePerMuxValue) {
  const registry::Channel channels[] = {
      {500, registry::Source::kCan, 1, true, true, 1, 50.0f, 0.0f, 1000.0f},
      {501, registry::Source::kCan, 1, true, true, 1, 10.0f, 0.0f, 1000.0f},
  };
  const registry::CanSignal signals[] = {
      {500, 0xF0, false, 0, 8, 16, false, false, 1.0, 0.0, true, 0, 8, 0},
      {501, 0xF0, false, 0, 8, 16, false, false, 1.0, 0.0, true, 0, 8, 1},
  };
  SimCanSource sim(signals, 2, channels, 2);
  ASSERT_EQ(sim.num_frames(), 2u);
  CanFrame out[4];
  ASSERT_EQ(sim.poll(0, out, 4), 2u);
  EXPECT_EQ(out[0].data[0], 0);
  EXPECT_EQ(out[1].data[0], 1);
  EXPECT_EQ(sim.poll(20, out, 4), 1u);  // channel 500 at 50 Hz, 501 at 10 Hz
  EXPECT_EQ(out[0].data[0], 0);
  Translator tr(signals, 2, channels, 2);
  Sample s[2];
  EXPECT_EQ(tr.translate(out[0], s, 2), 1u);
  EXPECT_EQ(s[0].channel_id, 500);
}
