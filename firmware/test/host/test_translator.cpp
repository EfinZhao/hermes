#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "golden.h"
#include "packet.h"
#include "translator.h"

using hermes::CanFrame;
using hermes::Extract;
using hermes::Sample;
using hermes::Translator;
namespace pk = hermes::packet;

namespace {

uint32_t bits_of(float f) {
  uint32_t bits;
  std::memcpy(&bits, &f, sizeof bits);
  return bits;
}

CanFrame frame(uint32_t id, const std::vector<uint8_t>& data, uint32_t t_ms = 1000, bool extended = false,
               uint8_t bus = 0) {
  CanFrame f{t_ms, id, extended, bus, static_cast<uint8_t>(data.size()), {}};
  std::memcpy(f.data, data.data(), data.size());
  return f;
}

registry::CanSignal from_json(const nlohmann::json& c) {
  const auto& s = c["signal"];
  registry::CanSignal sig{1, 0x100, false, 0, s["start_bit"], s["length"], s["byte_order"] == "big_endian",
                          s["signed"], s["scale"], s["offset"], false, 0, 0, 0};
  if (c.contains("mux")) {
    sig.has_mux = true;
    sig.mux_start_bit = c["mux"]["start_bit"];
    sig.mux_length = c["mux"]["length"];
    sig.mux_value = c["mux"]["value"];
  }
  return sig;
}

}  // namespace

TEST(GoldenExtract, EveryCaseGivesTheSameDoubleAndFloat) {
  const auto doc = golden::load("can_extract.json");
  int checked = 0;
  for (const auto& c : doc["cases"]) {
    if (c["kind"] != "extract") continue;
    SCOPED_TRACE(c["name"].get<std::string>());
    auto data = golden::bytes(c["data"]);
    double value = 0;
    Extract got = hermes::extract_signal(data.data(), data.size(), from_json(c), value);
    const auto& want = c["result"];
    if (want.contains("error")) {
      EXPECT_EQ(got, want["error"] == "too_short" ? Extract::kTooShort : Extract::kMuxMismatch);
    } else {
      ASSERT_EQ(got, Extract::kOk);
      EXPECT_EQ(value, want["value"].get<double>());  // exact: same operations, same rounding
      EXPECT_EQ(bits_of(static_cast<float>(value)), golden::u32(want["value_bits"]));
    }
    ++checked;
  }
  EXPECT_GT(checked, 200);
}

TEST(GoldenExtract, ClampingCases) {
  const auto doc = golden::load("can_extract.json");
  int checked = 0;
  for (const auto& c : doc["cases"]) {
    if (c["kind"] != "quality") continue;
    SCOPED_TRACE(c["name"].get<std::string>());
    float out;
    uint8_t q = hermes::apply_quality(c["value"].get<double>(), c["min"].get<float>(), c["max"].get<float>(), out);
    EXPECT_EQ(q, c["result"]["quality"]);
    EXPECT_EQ(bits_of(out), golden::u32(c["result"]["value_bits"]));
    ++checked;
  }
  EXPECT_GT(checked, 0);
}

TEST(ApplyQuality, NanIsKeptAndFlaggedInvalid) {
  float out;
  EXPECT_EQ(hermes::apply_quality(std::nan(""), 0.0f, 1.0f, out), pk::kQualityInvalid);
  EXPECT_TRUE(std::isnan(out));
}

// The real registry: 0x640 carries engine speed (100), manifold pressure (300) and throttle (302),
// all Motorola 16-bit; 0x649 carries coolant (101) and battery voltage (102).
TEST(Translator, RegistryFrameGivesEveryChannelInIt) {
  Translator t;
  Sample out[8];
  // rpm 0x1f40 = 8000, manifold 0x03e8 * 0.1 = 100.0 kPa, throttle 0x01f4 * 0.1 = 50.0 %
  size_t n = t.translate(frame(0x640, {0x1f, 0x40, 0x03, 0xe8, 0x00, 0x00, 0x01, 0xf4}, 1234), out, 8);
  ASSERT_EQ(n, 3u);
  EXPECT_EQ(out[0].channel_id, 100);
  EXPECT_EQ(out[0].value, 8000.0f);
  EXPECT_EQ(out[1].channel_id, 300);
  EXPECT_EQ(out[1].value, static_cast<float>(1000 * 0.1));
  EXPECT_EQ(out[2].channel_id, 302);
  EXPECT_EQ(out[2].value, static_cast<float>(500 * 0.1));
  for (size_t i = 0; i < n; ++i) {
    EXPECT_EQ(out[i].t_ms, 1234u);
    EXPECT_EQ(out[i].quality, 0);
  }
  EXPECT_EQ(t.stats().frames, 1u);
  EXPECT_EQ(t.stats().samples, 3u);
}

TEST(Translator, ScaleAndOffset) {
  Translator t;
  Sample out[8];
  // coolant raw 0x7d - 40 = 85 C (byte 0); battery raw 0x8c * 0.1 = 14.0 V (byte 5)
  ASSERT_EQ(t.translate(frame(0x649, {0x7d, 0, 0, 0, 0, 0x8c, 0, 0}), out, 8), 2u);
  EXPECT_EQ(out[0].channel_id, 101);
  EXPECT_EQ(out[0].value, 85.0f);
  EXPECT_EQ(out[1].channel_id, 102);
  EXPECT_EQ(out[1].value, static_cast<float>(140 * 0.1));
}

TEST(Translator, OutOfRangeValuesAreClampedAndFlagged) {
  Translator t;
  Sample out[8];
  ASSERT_EQ(t.translate(frame(0x640, {0xff, 0xff, 0, 0, 0, 0, 0, 0}), out, 8), 3u);  // 65535 rpm
  EXPECT_EQ(out[0].value, 16000.0f);
  EXPECT_EQ(out[0].quality, pk::kQualityClamped);
  EXPECT_EQ(out[1].quality, 0);
  EXPECT_EQ(t.stats().clamped, 1u);
}

TEST(Translator, FramesNotInTheRegistryAreDropped) {
  Translator t;
  Sample out[8];
  EXPECT_EQ(t.translate(frame(0x123, {1, 2, 3, 4, 5, 6, 7, 8}), out, 8), 0u);
  EXPECT_EQ(t.translate(frame(0x640, {0x1f, 0x40, 0, 0, 0, 0, 0, 0}, 0, true), out, 8), 0u);   // 29-bit 0x640
  EXPECT_EQ(t.translate(frame(0x640, {0x1f, 0x40, 0, 0, 0, 0, 0, 0}, 0, false, 1), out, 8), 0u);  // bus 1
  EXPECT_EQ(t.stats().frames, 3u);
  EXPECT_EQ(t.stats().unknown, 3u);
  EXPECT_EQ(t.stats().samples, 0u);
}

TEST(Translator, ShortFrameSkipsTheSignalsItCannotHold) {
  Translator t;
  Sample out[8];
  // 4 bytes: rpm (bytes 0-1) and manifold (bytes 2-3) fit, throttle (bytes 6-7) doesn't
  ASSERT_EQ(t.translate(frame(0x640, {0x1f, 0x40, 0x03, 0xe8}), out, 8), 2u);
  EXPECT_EQ(t.stats().too_short, 1u);
  EXPECT_EQ(t.stats().unknown, 0u);
  CanFrame lying = frame(0x640, {0x1f, 0x40, 0, 0, 0, 0, 0, 0});
  lying.dlc = 15;  // CAN FD lengths, or a bad driver: never read past 8 bytes
  EXPECT_EQ(t.translate(lying, out, 8), 3u);
}

TEST(Translator, NeverReadsPastEightBytes) {
  const registry::Channel channels[] = {{500, registry::Source::kCan, 1, true, true, 1, 10.0f, 0.0f, 255.0f}};
  const registry::CanSignal signals[] = {{500, 0x10, false, 0, 64, 8, false, false, 1.0, 0.0, false, 0, 0, 0}};  // byte 8
  Translator t(signals, 1, channels, 1);
  CanFrame f = frame(0x10, {1, 2, 3, 4, 5, 6, 7, 8});
  f.dlc = 15;
  Sample out[1];
  EXPECT_EQ(t.translate(f, out, 1), 0u);
  EXPECT_EQ(t.stats().too_short, 1u);
}

TEST(Translator, FullBufferIsCountedNotOverrun) {
  Translator t;
  Sample out[2] = {};
  Sample guard{};
  EXPECT_EQ(t.translate(frame(0x640, {0x1f, 0x40, 0, 0, 0, 0, 0, 0}), out, 1), 1u);
  EXPECT_EQ(out[1].channel_id, guard.channel_id);
  EXPECT_EQ(t.stats().overflow, 2u);
}

TEST(Translator, MultiplexedSignalsReadOnlyTheirOwnFrames) {
  const registry::Channel channels[] = {
      {500, registry::Source::kCan, 1, true, true, 1, 10.0f, 0.0f, 70000.0f},
      {501, registry::Source::kCan, 1, true, true, 1, 10.0f, 0.0f, 70000.0f},
  };
  // E888 style: byte 0 selects which signal bytes 1-2 hold (Intel)
  const registry::CanSignal signals[] = {
      {500, 0xF0, false, 0, 8, 16, false, false, 1.0, 0.0, true, 0, 8, 0},
      {501, 0xF0, false, 0, 8, 16, false, false, 1.0, 0.0, true, 0, 8, 1},
  };
  Translator t(signals, 2, channels, 2);
  Sample out[4];
  ASSERT_EQ(t.translate(frame(0xF0, {0, 0x34, 0x12}), out, 4), 1u);
  EXPECT_EQ(out[0].channel_id, 500);
  EXPECT_EQ(out[0].value, 0x1234);
  ASSERT_EQ(t.translate(frame(0xF0, {1, 0x78, 0x56}), out, 4), 1u);
  EXPECT_EQ(out[0].channel_id, 501);
  EXPECT_EQ(out[0].value, 0x5678);
  EXPECT_EQ(t.translate(frame(0xF0, {2, 0, 0}), out, 4), 0u);  // a selector nobody uses
  EXPECT_EQ(t.stats().unknown, 0u);                             // the frame id is still a known one
}

TEST(Registry, EveryCanSignalHasAnActiveCanChannel) {
  for (const auto& s : registry::kCanSignals) {
    bool found = false;
    for (const auto& ch : registry::kChannels) found |= ch.id == s.channel_id && ch.source == registry::Source::kCan;
    EXPECT_TRUE(found) << s.channel_id;
  }
}
