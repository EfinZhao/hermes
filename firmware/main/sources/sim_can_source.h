// A simulated CAN bus: builds the frames the registry's CAN signals live in, filled with slow sine
// waves inside each channel's range, so the pipeline runs with no car and no CAN hardware (QEMU,
// a bare board, the demo fallback). It is the C++ cousin of tools/fake_car.py, one level lower:
// fake_car sends packets, this sends frames, which then go through the real translator.
#pragma once

#include <cstddef>
#include <cstdint>

#include "registry_gen.h"
#include "translator.h"

namespace hermes {

// Writes `value` into `data` as `signal` (the inverse of extract_signal): raw = round((value - offset)
// / scale), limited to what the field can hold. A multiplexed signal also gets its selector.
void encode_signal(uint8_t* data, const registry::CanSignal& signal, double value);

class SimCanSource {
 public:
  static constexpr size_t kMaxFrames = 64;  // distinct frames (id, bus, mux value) simulated

  SimCanSource(const registry::CanSignal* signals = registry::kCanSignals, size_t num_signals = registry::kNumCanSignals,
               const registry::Channel* channels = registry::kChannels, size_t num_channels = registry::kNumChannels);

  // Writes the frames due by `now_ms` (each frame repeats at its fastest channel's rate_hz) to
  // `out`, at most `max`, and returns how many. Frames left over are sent on the next call.
  size_t poll(uint32_t now_ms, CanFrame* out, size_t max);

  size_t num_frames() const { return num_frames_; }

 private:
  struct Frame {
    uint32_t id;
    bool extended;
    uint8_t bus;
    bool has_mux;
    uint8_t mux_value;
    uint32_t period_ms;
    uint32_t next_ms;
  };

  void fill(const Frame& frame, uint32_t now_ms, CanFrame& out) const;
  const registry::Channel* channel(uint16_t id) const;

  const registry::CanSignal* signals_;
  size_t num_signals_;
  const registry::Channel* channels_;
  size_t num_channels_;
  Frame frames_[kMaxFrames];
  size_t num_frames_ = 0;
  bool started_ = false;
};

}  // namespace hermes
