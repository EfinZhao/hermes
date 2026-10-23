// Firmware entry point: checks the packet code, brings up the network and the UDP link, starts the
// pipeline (pipeline.h), then reports its counters every 5 s.
#include <cinttypes>
#include <cstring>

#include "clock.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "link_udp.h"
#include "network.h"
#include "packet.h"
#include "pipeline.h"
#include "registry_gen.h"
#include "sdkconfig.h"

static const char* TAG = "hermes";
static hermes::UdpLink* g_link = nullptr;

static void on_network(bool up) {
  if (g_link) g_link->set_up(up);
}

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
  static hermes::UdpLink link(CONFIG_HERMES_DEST_IP, CONFIG_HERMES_DEST_PORT, CONFIG_HERMES_LOCAL_PORT);
  hermes::Link* out = nullptr;
  if (hermes::network::start(on_network)) {
    if (link.open()) {
      g_link = &link;
      out = &link;
      ESP_LOGI(TAG, "sending LIVE packets to %s:%d", CONFIG_HERMES_DEST_IP, CONFIG_HERMES_DEST_PORT);
    } else {
      ESP_LOGE(TAG, "cannot open UDP link to %s:%d", CONFIG_HERMES_DEST_IP, CONFIG_HERMES_DEST_PORT);
    }
  }
  hermes::pipeline::start(out);
  const auto& s = hermes::pipeline::stats();
  while (true) {
    vTaskDelay(pdMS_TO_TICKS(5000));
    ESP_LOGI(TAG,
             "uptime %" PRIu32 " ms: %" PRIu32 " frames (%" PRIu32 " dropped), %" PRIu32 " samples, %" PRIu32
             " windows, %" PRIu32 " packets (%" PRIu32 " dropped, %" PRIu32 " sent, %" PRIu32 " unsent)",
             hermes::now_ms(), s.frames.load(), s.frames_dropped.load(), s.samples.load(), s.windows.load(),
             s.packets.load(), s.packets_dropped.load(), s.packets_sent.load(), s.packets_unsent.load());
    if (const auto* can = hermes::pipeline::can_stats()) {
      ESP_LOGI(TAG, "CAN: %" PRIu32 " frames, %" PRIu32 " queue full, %" PRIu32 " bus errors%s", can->frames.load(),
               can->queue_full.load(), can->bus_errors.load(),
               can->frames.load() == 0 && can->bus_errors.load() > 0 ? " (wrong bitrate?)" : "");
    }
  }
}
