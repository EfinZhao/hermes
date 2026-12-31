#include "clock.h"

#ifdef ESP_PLATFORM  // defined by the ESP-IDF build

#include "esp_timer.h"

namespace hermes {

// esp_timer counts microseconds since boot in 64 bits: it does not depend on the FreeRTOS tick
// rate and can be read from an interrupt.
uint32_t now_ms() { return ms_from_us(static_cast<uint64_t>(esp_timer_get_time())); }

}  // namespace hermes

#else  // laptop build, for host tests: "boot" is when the program started

#include <chrono>

namespace hermes {
namespace {
const auto kBoot = std::chrono::steady_clock::now();
}

uint32_t now_ms() {
  auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - kBoot);
  return ms_from_us(static_cast<uint64_t>(us.count()));
}

}  // namespace hermes

#endif
