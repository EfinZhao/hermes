#include "sources/can_source.h"

#include <cstring>

namespace hermes {

bool make_can_frame(uint32_t id, bool extended, bool rtr, uint16_t dlc, const uint8_t* data, uint32_t t_ms,
                    CanFrame& out) {
  if (rtr) return false;
  out.t_ms = t_ms;
  out.id = id & (extended ? 0x1FFFFFFFu : 0x7FFu);
  out.extended = extended;
  out.bus = 0;  // one TWAI controller on the ESP32; a second bus would set this
  out.dlc = static_cast<uint8_t>(dlc < 8 ? dlc : 8);
  std::memset(out.data, 0, sizeof out.data);
  if (data != nullptr) std::memcpy(out.data, data, out.dlc);
  return true;
}

}  // namespace hermes

#ifdef ESP_PLATFORM

#include "clock.h"
#include "esp_log.h"
#include "esp_twai.h"
#include "esp_twai_onchip.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

namespace hermes {
namespace {
const char* TAG = "can";
}

// The driver's callbacks. They run in the TWAI interrupt, so they only copy, count and queue.
struct CanSourceIsr {
  static bool on_rx(twai_node_handle_t node, const twai_rx_done_event_data_t*, void* ctx) {
    auto* self = static_cast<CanSource*>(ctx);
    uint8_t data[8];
    twai_frame_t rx{};
    rx.buffer = data;
    rx.buffer_len = sizeof data;
    if (twai_node_receive_from_isr(node, &rx) != ESP_OK) return false;
    CanFrame frame;
    if (!make_can_frame(rx.header.id, rx.header.ide, rx.header.rtr, rx.header.dlc, data, now_ms(), frame)) {
      ++self->stats_.remote_frames;
      return false;
    }
    BaseType_t woken = pdFALSE;
    if (xQueueSendFromISR(static_cast<QueueHandle_t>(self->queue_), &frame, &woken) == pdTRUE) {
      ++self->stats_.frames;
    } else {
      ++self->stats_.queue_full;
    }
    return woken == pdTRUE;  // wake the process task at once if it was waiting for this frame
  }

  static bool on_error(twai_node_handle_t, const twai_error_event_data_t*, void* ctx) {
    ++static_cast<CanSource*>(ctx)->stats_.bus_errors;
    return false;
  }

  static bool on_state(twai_node_handle_t, const twai_state_change_event_data_t*, void* ctx) {
    ++static_cast<CanSource*>(ctx)->stats_.state_changes;
    return false;
  }
};

bool CanSource::start(const Config& config, void* queue) {
  queue_ = queue;
  twai_onchip_node_config_t node_config{};
  node_config.io_cfg.tx = static_cast<gpio_num_t>(config.tx_gpio);
  node_config.io_cfg.rx = static_cast<gpio_num_t>(config.rx_gpio);
  node_config.io_cfg.quanta_clk_out = GPIO_NUM_NC;
  node_config.io_cfg.bus_off_indicator = GPIO_NUM_NC;
  node_config.bit_timing.bitrate = config.bitrate;
  node_config.tx_queue_depth = 1;
  node_config.flags.enable_listen_only = 1;  // never transmit, never ACK: required on the car's bus
  node_config.flags.no_receive_rtr = 1;

  twai_node_handle_t node = nullptr;
  esp_err_t err = twai_new_node_onchip(&node_config, &node);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "TWAI init failed: %s", esp_err_to_name(err));
    return false;
  }
  twai_event_callbacks_t callbacks{};
  callbacks.on_rx_done = CanSourceIsr::on_rx;
  callbacks.on_error = CanSourceIsr::on_error;
  callbacks.on_state_change = CanSourceIsr::on_state;
  ESP_ERROR_CHECK(twai_node_register_event_callbacks(node, &callbacks, this));
  ESP_ERROR_CHECK(twai_node_enable(node));
  node_ = node;
  ESP_LOGI(TAG, "listening (listen-only) at %u bit/s, RX GPIO %d, TX GPIO %d", unsigned(config.bitrate),
           config.rx_gpio, config.tx_gpio);
  return true;
}

}  // namespace hermes

#endif  // ESP_PLATFORM
