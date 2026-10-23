// Firmware entry point. For now it only proves the project builds and boots; the tasks
// (CAN source, translator, packetizer, sender) are wired here in #10.
#include "esp_log.h"
#include "registry_gen.h"

static const char* TAG = "hermes";

extern "C" void app_main(void) {
  ESP_LOGI(TAG, "device %u, registry v%u, %u channels, %u CAN signals",
           unsigned{registry::kDeviceId}, unsigned{registry::kRegistryVersion},
           unsigned(registry::kNumChannels), unsigned(registry::kNumCanSignals));
}
