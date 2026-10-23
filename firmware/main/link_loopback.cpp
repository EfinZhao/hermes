#include "link_loopback.h"

#include <cstring>

namespace hermes {

bool LoopbackLink::send(const uint8_t* data, size_t len) {
  if (!up_ || count_ == kCapacity || len > kMaxPacketBytes) return false;
  Slot& slot = slots_[(head_ + count_) % kCapacity];
  slot.len = len;
  std::memcpy(slot.data, data, len);
  ++count_;
  return true;
}

size_t LoopbackLink::receive(uint8_t* buf, size_t capacity, uint32_t) {
  if (count_ == 0) return 0;
  Slot& slot = slots_[head_];
  head_ = (head_ + 1) % kCapacity;
  --count_;
  if (slot.len > capacity) return 0;  // dropped, as the Link contract says
  std::memcpy(buf, slot.data, slot.len);
  return slot.len;
}

}  // namespace hermes
