// The device clock: milliseconds since boot. Every timestamp the firmware makes (packet base_ms,
// record dt_ms, CAN frame times) comes from now_ms(), so all of them share one timebase.
#pragma once

#include <cstdint>

namespace hermes {

// Milliseconds since boot. Wraps from 4294967295 to 0 after 49.7 days, like base_ms in the packet
// header, so take differences with elapsed_ms() instead of comparing with <.
uint32_t now_ms();

// Converts a 64-bit microsecond count (what the hardware timer gives) to wrapping u32 milliseconds.
constexpr uint32_t ms_from_us(uint64_t us) { return static_cast<uint32_t>(us / 1000); }

// Milliseconds from `earlier` to `later`. Unsigned subtraction stays correct across the wrap.
constexpr uint32_t elapsed_ms(uint32_t earlier, uint32_t later) { return later - earlier; }

}  // namespace hermes
