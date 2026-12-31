// The translator: turns a raw CAN frame into channel samples, using the CAN signal table in
// registry_gen.h. Plain code with no hardware dependency; messaging/golden/can_extract.json is the
// answer key (computed by msgcodec.extract_channel and apply_quality).
//
// Every frame, known or not, also goes to the LOG stream unchanged as a RAW_CAN record; that is the
// caller's job (#10), so a frame the registry doesn't know is dropped here but still logged raw.
#pragma once

#include <cstddef>
#include <cstdint>

#include "registry_gen.h"

namespace hermes {

// One frame as the CAN source (#12) delivers it, stamped with now_ms() on arrival.
struct CanFrame {
  uint32_t t_ms;
  uint32_t id;  // 11- or 29-bit identifier, without a flag bit
  bool extended;
  uint8_t bus;
  uint8_t dlc;      // number of valid bytes in data, 0 to 8
  uint8_t data[8];
};

// One channel value at one time: what the packetizer (#10) batches into DATA records.
struct Sample {
  uint32_t t_ms;
  uint16_t channel_id;
  float value;
  uint8_t quality;  // packet::kQuality* bits
};

// Why extract_signal() gave no value.
enum class Extract : uint8_t { kOk, kTooShort, kMuxMismatch };

// Reads one signal out of `len` frame bytes, numbered as in a DBC file: raw * scale + offset, as a
// double (same as msgcodec.extract_signal). A multiplexed signal first checks its selector.
Extract extract_signal(const uint8_t* data, size_t len, const registry::CanSignal& signal, double& value);

// Clamps `value` to [min, max] like msgcodec.apply_quality: out of range gives the nearest limit and
// kQualityClamped; NaN is kept and flagged kQualityInvalid. Returns the quality bits.
uint8_t apply_quality(double value, float min, float max, float& out);

class Translator {
 public:
  struct Stats {
    uint32_t frames = 0;     // frames seen
    uint32_t unknown = 0;    // frames no signal reads from
    uint32_t samples = 0;    // samples produced
    uint32_t too_short = 0;  // signals skipped because the frame had too few bytes
    uint32_t clamped = 0;    // samples outside their registry range
    uint32_t overflow = 0;   // samples dropped because the caller's buffer was full
  };

  // Uses the tables from registry_gen.h unless given others (tests use their own).
  Translator(const registry::CanSignal* signals = registry::kCanSignals, size_t num_signals = registry::kNumCanSignals,
             const registry::Channel* channels = registry::kChannels, size_t num_channels = registry::kNumChannels);

  // Writes the samples in `frame` to `out` (at most `max_samples`) and returns how many.
  size_t translate(const CanFrame& frame, Sample* out, size_t max_samples);

  const Stats& stats() const { return stats_; }

 private:
  const registry::Channel* channel(uint16_t id) const;

  const registry::CanSignal* signals_;
  size_t num_signals_;
  const registry::Channel* channels_;
  size_t num_channels_;
  Stats stats_;
};

}  // namespace hermes
