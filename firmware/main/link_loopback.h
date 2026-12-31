// A link that keeps what is sent and hands it back on receive(): a stand-in radio for tests.
#pragma once

#include <cstddef>
#include <cstdint>

#include "link.h"

namespace hermes {

class LoopbackLink : public Link {
 public:
  static constexpr size_t kCapacity = 8;          // packets held
  static constexpr size_t kMaxPacketBytes = 1400;  // largest packet held

  bool up() const override { return up_; }
  void set_up(bool up) { up_ = up; }

  // False when down, when full (nothing is overwritten), or when the packet is too big.
  bool send(const uint8_t* data, size_t len) override;
  // Gives back the oldest packet; never waits, whatever `timeout_ms` says.
  size_t receive(uint8_t* buf, size_t capacity, uint32_t timeout_ms) override;

  size_t pending() const { return count_; }

 private:
  struct Slot {
    size_t len;
    uint8_t data[kMaxPacketBytes];
  };
  Slot slots_[kCapacity];
  size_t head_ = 0;  // oldest packet
  size_t count_ = 0;
  bool up_ = true;
};

}  // namespace hermes
