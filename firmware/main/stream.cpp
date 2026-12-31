#include "stream.h"

namespace hermes {

SampleStream::SampleStream(StreamKind kind, Packetizer& packetizer, Sample* buffer, size_t capacity,
                           const registry::Channel* channels, size_t num_channels)
    : kind_(kind),
      packetizer_(packetizer),
      buffer_(buffer),
      capacity_(capacity),
      channels_(channels),
      num_channels_(num_channels < kMaxChannels ? num_channels : kMaxChannels) {}

bool SampleStream::add(const Sample& sample) {
  size_t i = 0;
  while (i < num_channels_ && channels_[i].id != sample.channel_id) ++i;
  if (i == num_channels_) {  // not an active channel: never sent
    ++stats_.thinned;
    return false;
  }
  const registry::Channel& ch = channels_[i];
  bool keep = kind_ == StreamKind::kLog ? ch.log : ch.live;
  if (keep && kind_ == StreamKind::kLive && ch.priority == 2 && ch.live_decimate > 1) {
    keep = decimate_count_[i] == 0;
    decimate_count_[i] = static_cast<uint16_t>((decimate_count_[i] + 1) % ch.live_decimate);
  }
  if (!keep) {
    ++stats_.thinned;
    return false;
  }
  if (size_ == capacity_) {
    ++stats_.overflow;
    return false;
  }
  buffer_[size_++] = sample;
  ++stats_.kept;
  return true;
}

}  // namespace hermes
