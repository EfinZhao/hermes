// Firmware entry point. For now it only proves the project builds, boots and keeps time; the tasks
// (CAN source, translator, packetizer, sender) are wired here in #10.
#include <cinttypes>
#include <cstring>

#include "clock.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "packet.h"
#include "registry_gen.h"

static const char* TAG = "hermes";

// The host tests check packet.cpp against every golden packet; this repeats the two smallest
// checks on the chip itself, in case its compiler or CPU disagrees with the laptop's.
static bool packet_self_test() {
  namespace pk = hermes::packet;
  const auto* check = reinterpret_cast<const uint8_t*>("123456789");
  if (pk::crc32(check, 9) != 0xCBF43926u) return false;

  // The spec example: one DATA record, channel 100 = 8000.0 at 1000 ms.
  static const uint8_t kExample[] = {0x48, 0x4d, 0x01, 0x00, 0x14, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00,
                                     0x00, 0xe8, 0x03, 0x00, 0x00, 0x01, 0x00, 0x09, 0x00, 0x64, 0x00,
                                     0x00, 0x00, 0x00, 0x00, 0xfa, 0x45, 0x00, 0xf6, 0x19, 0x66, 0x76};
  pk::DataRecord record{100, 0, 8000.0f, 0};
  uint8_t out[sizeof kExample];
  size_t n = pk::encode(pk::PacketInfo{20, 1, 0, 1000}, &record, 1, out, sizeof out);
  return n == sizeof kExample && std::memcmp(out, kExample, n) == 0;
}

extern "C" void app_main(void) {
  ESP_LOGI(TAG, "device %u, registry v%u, %u channels, %u CAN signals",
           unsigned{registry::kDeviceId}, unsigned{registry::kRegistryVersion},
           unsigned(registry::kNumChannels), unsigned(registry::kNumCanSignals));
  if (packet_self_test()) {
    ESP_LOGI(TAG, "packet self-test passed");
  } else {
    ESP_LOGE(TAG, "packet self-test FAILED: this build would send packets receivers reject");
  }
  while (true) {
    ESP_LOGI(TAG, "uptime %" PRIu32 " ms", hermes::now_ms());
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}
