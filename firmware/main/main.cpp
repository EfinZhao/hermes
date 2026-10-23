// Firmware entry point. For now it only proves the project builds, boots and keeps time; the tasks
// (CAN source, translator, packetizer, sender) are wired here in #10.
#include <cinttypes>

#include "clock.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "registry_gen.h"

static const char* TAG = "hermes";

extern "C" void app_main(void) {
  ESP_LOGI(TAG, "device %u, registry v%u, %u channels, %u CAN signals",
           unsigned{registry::kDeviceId}, unsigned{registry::kRegistryVersion},
           unsigned(registry::kNumChannels), unsigned(registry::kNumCanSignals));
  while (true) {
    ESP_LOGI(TAG, "uptime %" PRIu32 " ms", hermes::now_ms());
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}
