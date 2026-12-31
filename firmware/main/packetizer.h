// The packetizer: turns one batch window of samples (or raw CAN frames) into packets and owns the
// stream's seq counter. Same rules as msgcodec.Packetizer, checked against the golden "packetize"
// cases: sort by time (equal times keep their order), fill each packet up to max_packet_bytes,
// base_ms = the packet's first record time, dt_ms = record time - base_ms, seq + 1 per packet.
// Each stream (LIVE, LOG) has its own Packetizer, so each has its own seq.
#pragma once

#include <cstddef>
#include <cstdint>

#include "packet.h"
#include "translator.h"

namespace hermes {

class Packetizer {
 public:
  // The largest max_packet_bytes the registry allows (param 2), so the buffers below always fit.
  static constexpr size_t kLargestPacket = 1400;

  Packetizer(uint8_t device_id, uint16_t registry_version, size_t max_packet_bytes = packet::kMaxPacketBytes);

  // False (and no change) unless one RAW_CAN record fits and it is at most kLargestPacket.
  bool set_max_packet_bytes(size_t bytes);
  size_t max_packet_bytes() const { return max_packet_bytes_; }

  uint32_t seq() const { return seq_; }  // seq of the next packet
  void set_seq(uint32_t seq) { seq_ = seq; }

  // Sorts `items` in place by time, then calls sink(const uint8_t* packet, size_t len) once per
  // packet. The bytes are only valid during the call, so the sink copies them. Returns the number
  // of packets. A packet also ends early if its next record would be more than 65535 ms after its
  // base_ms (dt_ms is 16 bits); msgcodec raises an error there instead, and a batch window never
  // gets that long.
  template <typename Sink>
  size_t build(Sample* items, size_t n, uint8_t flags, Sink&& sink) {
    sort(items, n);
    return emit(items, n, flags, sink);
  }
  template <typename Sink>
  size_t build(CanFrame* items, size_t n, uint8_t flags, Sink&& sink) {
    sort(items, n);
    return emit(items, n, flags, sink);
  }

 private:
  template <typename Item, typename Sink>
  size_t emit(const Item* items, size_t n, uint8_t flags, Sink& sink) {
    size_t packets = 0;
    while (n > 0) {
      size_t used = 0;
      size_t len = encode_next(items, n, flags, used);
      sink(static_cast<const uint8_t*>(buf_), len);
      items += used;
      n -= used;
      ++packets;
    }
    return packets;
  }

  static void sort(Sample* items, size_t n);
  static void sort(CanFrame* items, size_t n);
  // Encodes the next packet from the front of `items` into buf_; `used` = how many items it took.
  size_t encode_next(const Sample* items, size_t n, uint8_t flags, size_t& used);
  size_t encode_next(const CanFrame* items, size_t n, uint8_t flags, size_t& used);
  packet::PacketInfo next_info(uint32_t base_ms, uint8_t flags);

  uint8_t device_id_;
  uint16_t registry_version_;
  size_t max_packet_bytes_ = packet::kMaxPacketBytes;
  uint32_t seq_ = 0;
  uint8_t buf_[kLargestPacket];
  packet::DataRecord data_[(kLargestPacket - packet::kOverhead) / packet::kDataRecordSize];
  packet::RawCanRecord raw_[(kLargestPacket - packet::kOverhead) / packet::kRawCanRecordSize];
};

}  // namespace hermes
