// A stream collects one batch window of samples and turns them into packets with its own
// Packetizer (so its own seq). Which samples it keeps depends on its kind:
//   LIVE: channels with `live: true`; priority 2 channels keep only 1 of every live_decimate samples.
//   LOG:  channels with `log: true`, every sample.
// Same thinning as tools/fake_car.py: a channel's 1st, (n+1)th, (2n+1)th ... sample goes live.
#pragma once

#include <cstddef>
#include <cstdint>

#include "packetizer.h"
#include "registry_gen.h"
#include "translator.h"

namespace hermes {

enum class StreamKind : uint8_t { kLive, kLog };

class SampleStream {
 public:
  struct Stats {
    uint32_t kept = 0;      // samples added to a window
    uint32_t thinned = 0;   // samples this stream doesn't carry (not live/log, or decimated)
    uint32_t overflow = 0;  // samples dropped because the window was full
    uint32_t packets = 0;   // packets built
  };

  static constexpr size_t kMaxChannels = 256;  // decimation counters kept; the registry has fewer active
  static_assert(registry::kNumChannels <= kMaxChannels, "raise SampleStream::kMaxChannels");

  // `buffer` holds one window; the caller owns it (a static array on the device). Uses the channel
  // table from registry_gen.h unless given another (tests use their own; at most kMaxChannels).
  SampleStream(StreamKind kind, Packetizer& packetizer, Sample* buffer, size_t capacity,
               const registry::Channel* channels = registry::kChannels, size_t num_channels = registry::kNumChannels);

  // Adds a sample to the current window if this stream carries it. False if not, or if full.
  bool add(const Sample& sample);

  // Ends the window: builds its packets (sink as in Packetizer::build) and starts an empty one.
  template <typename Sink>
  size_t flush(uint8_t flags, Sink&& sink) {
    size_t n = packetizer_.build(buffer_, size_, flags, sink);
    size_ = 0;
    stats_.packets += static_cast<uint32_t>(n);
    return n;
  }

  size_t size() const { return size_; }
  const Stats& stats() const { return stats_; }
  Packetizer& packetizer() { return packetizer_; }

 private:
  StreamKind kind_;
  Packetizer& packetizer_;
  Sample* buffer_;
  size_t capacity_;
  size_t size_ = 0;
  const registry::Channel* channels_;
  size_t num_channels_;
  uint16_t decimate_count_[kMaxChannels] = {};  // samples seen per channel, mod live_decimate
  Stats stats_;
};

}  // namespace hermes
