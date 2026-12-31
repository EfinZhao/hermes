#include "packetizer.h"

#include <cstring>

namespace hermes {
namespace {

// True if time `a` is after `b`. Compares the signed difference, so a window that straddles the u32
// clock wrap (every 49.7 days) still sorts in time order.
bool later(uint32_t a, uint32_t b) { return static_cast<int32_t>(a - b) > 0; }

// Insertion sort by t_ms: stable (equal times keep their order), needs no extra memory, and runs in
// about one pass when the input is already nearly in time order, which it is (samples arrive as
// frames do).
template <typename Item>
void sort_by_time(Item* items, size_t n) {
  for (size_t i = 1; i < n; ++i) {
    Item item = items[i];
    size_t j = i;
    for (; j > 0 && later(items[j - 1].t_ms, item.t_ms); --j) items[j] = items[j - 1];
    items[j] = item;
  }
}

// How many items, from the front, go in one packet: at most `per_packet`, and none more than
// 65535 ms after the first.
template <typename Item>
size_t chunk(const Item* items, size_t n, size_t per_packet) {
  size_t count = 1;
  while (count < n && count < per_packet && items[count].t_ms - items[0].t_ms <= 0xFFFF) ++count;
  return count;
}

}  // namespace

Packetizer::Packetizer(uint8_t device_id, uint16_t registry_version, size_t max_packet_bytes)
    : device_id_(device_id), registry_version_(registry_version) {
  set_max_packet_bytes(max_packet_bytes);
}

bool Packetizer::set_max_packet_bytes(size_t bytes) {
  if (bytes < packet::packet_size(packet::kRawCanRecordSize, 1) || bytes > kLargestPacket) return false;
  max_packet_bytes_ = bytes;
  return true;
}

void Packetizer::sort(Sample* items, size_t n) { sort_by_time(items, n); }
void Packetizer::sort(CanFrame* items, size_t n) { sort_by_time(items, n); }

packet::PacketInfo Packetizer::next_info(uint32_t base_ms, uint8_t flags) {
  return packet::PacketInfo{device_id_, registry_version_, seq_++, base_ms, flags};  // seq wraps at 2^32
}

size_t Packetizer::encode_next(const Sample* items, size_t n, uint8_t flags, size_t& used) {
  used = chunk(items, n, (max_packet_bytes_ - packet::kOverhead) / packet::kDataRecordSize);
  for (size_t i = 0; i < used; ++i) {
    data_[i] = {items[i].channel_id, static_cast<uint16_t>(items[i].t_ms - items[0].t_ms), items[i].value,
                items[i].quality};
  }
  return packet::encode(next_info(items[0].t_ms, flags), data_, used, buf_, sizeof buf_);
}

size_t Packetizer::encode_next(const CanFrame* items, size_t n, uint8_t flags, size_t& used) {
  used = chunk(items, n, (max_packet_bytes_ - packet::kOverhead) / packet::kRawCanRecordSize);
  for (size_t i = 0; i < used; ++i) {
    const CanFrame& f = items[i];
    packet::RawCanRecord& r = raw_[i];
    r.dt_ms = static_cast<uint16_t>(f.t_ms - items[0].t_ms);
    r.can_id = f.id | (f.extended ? packet::kCanExtended : 0);
    r.bus = f.bus;
    r.dlc = f.dlc;
    size_t len = f.dlc < 8 ? f.dlc : 8;
    std::memset(r.data, 0, sizeof r.data);  // bytes past dlc are 0 on the wire, whatever the driver left there
    std::memcpy(r.data, f.data, len);
  }
  return packet::encode(next_info(items[0].t_ms, flags), raw_, used, buf_, sizeof buf_);
}

}  // namespace hermes
