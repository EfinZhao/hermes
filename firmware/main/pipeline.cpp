#include "pipeline.h"

#include <cstring>

#include "clock.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "packetizer.h"
#include "registry_gen.h"
#include "sdkconfig.h"
#include "sources/can_source.h"
#include "sources/sim_can_source.h"
#include "stream.h"
#include "translator.h"

namespace hermes::pipeline {
namespace {

const char* TAG = "pipeline";

constexpr size_t kFrameQueueDepth = 256;   // ~50 ms of a busy 1 Mbit/s bus
constexpr size_t kPacketQueueDepth = 16;   // 1.6 s of LIVE packets at one per 100 ms window
constexpr size_t kWindowSamples = 2048;    // LIVE samples one window can hold
constexpr uint32_t kSourcePollMs = 5;      // how often the simulated bus is polled

#ifdef HERMES_SLOW_SENDER_MS  // test hook: idf.py -B build-slow -DHERMES_SLOW_SENDER_MS=300 qemu
constexpr uint32_t kSlowSenderMs = HERMES_SLOW_SENDER_MS;
#else
constexpr uint32_t kSlowSenderMs = 0;
#endif

struct PacketBuf {
  uint16_t len;
  uint8_t data[Packetizer::kLargestPacket];
};

float param_default(uint16_t id, float fallback) {
  for (const auto& p : registry::kParams) {
    if (p.id == id) return p.default_value;
  }
  return fallback;
}

Stats g_stats;
Link* g_link = nullptr;
QueueHandle_t g_frames = nullptr;
QueueHandle_t g_packets = nullptr;

// Big buffers live here, not on task stacks.
Sample g_live_buffer[kWindowSamples];
PacketBuf g_out;      // packet being queued (process task)
PacketBuf g_dropped;  // where the oldest packet goes when the queue is full (process task)
PacketBuf g_sending;  // packet being sent (send task)

// The stages, built in start() rather than as globals: global constructors run before FreeRTOS
// starts, and on the ESP32 any float math there (SimCanSource does some) is a CPU exception.
struct Stages {
  Translator translator;
  Packetizer live_packetizer{registry::kDeviceId, registry::kRegistryVersion};
  SampleStream live{StreamKind::kLive, live_packetizer, g_live_buffer, kWindowSamples};
  SimCanSource sim;
  CanSource can;
};
Stages* g = nullptr;

// Never blocks: a full queue loses its oldest packet to make room.
void queue_packet(const uint8_t* data, size_t len) {
  g_out.len = static_cast<uint16_t>(len);
  std::memcpy(g_out.data, data, len);
  while (xQueueSend(g_packets, &g_out, 0) != pdTRUE) {
    if (xQueueReceive(g_packets, &g_dropped, 0) == pdTRUE) ++g_stats.packets_dropped;
  }
}

#if !CONFIG_HERMES_CAN_SOURCE_TWAI
// Polls the simulated bus; with TWAI the interrupt does this job (can_source.cpp).
void source_task(void*) {
  CanFrame frames[16];
  while (true) {
    size_t n = g->sim.poll(now_ms(), frames, 16);
    for (size_t i = 0; i < n; ++i) {
      ++g_stats.frames;
      if (xQueueSend(g_frames, &frames[i], 0) != pdTRUE) ++g_stats.frames_dropped;  // never wait
    }
    vTaskDelay(pdMS_TO_TICKS(kSourcePollMs));
  }
}
#endif

void process_task(void*) {
  const uint32_t window_ms = static_cast<uint32_t>(param_default(1, 100.0f));  // batch_window_ms
  g->live_packetizer.set_max_packet_bytes(static_cast<size_t>(param_default(2, 1200.0f)));  // max_packet_bytes
  uint32_t window_end = now_ms() + window_ms;
  Sample samples[32];
  while (true) {
    int32_t left = static_cast<int32_t>(window_end - now_ms());
    CanFrame frame;
    if (left > 0 && xQueueReceive(g_frames, &frame, pdMS_TO_TICKS(left)) == pdTRUE) {
      size_t n = g->translator.translate(frame, samples, 32);
      g_stats.samples += static_cast<uint32_t>(n);
      for (size_t i = 0; i < n; ++i) g->live.add(samples[i]);
      continue;
    }
    if (static_cast<int32_t>(window_end - now_ms()) > 0) continue;  // woke early
    g_stats.packets += static_cast<uint32_t>(g->live.flush(0, queue_packet));
    ++g_stats.windows;
    window_end += window_ms;
    if (static_cast<int32_t>(window_end - now_ms()) <= 0) window_end = now_ms() + window_ms;  // fell behind
  }
}

void send_task(void*) {
  while (true) {
    if (xQueueReceive(g_packets, &g_sending, portMAX_DELAY) != pdTRUE) continue;
    if (g_link == nullptr) continue;  // no network: built and counted only
    if (g_link->send(g_sending.data, g_sending.len)) {
      ++g_stats.packets_sent;
    } else {
      ++g_stats.packets_unsent;  // link down or refused; LIVE data is fire-and-forget
    }
    if (kSlowSenderMs) vTaskDelay(pdMS_TO_TICKS(kSlowSenderMs));
  }
}

}  // namespace

void start(Link* link) {
  if (g_frames != nullptr) return;
  static Stages stages;  // constructed here, on the first call, inside a task
  g = &stages;
  g_link = link;
  g_frames = xQueueCreate(kFrameQueueDepth, sizeof(CanFrame));
  g_packets = xQueueCreate(kPacketQueueDepth, sizeof(PacketBuf));
  configASSERT(g_frames && g_packets);
#if CONFIG_HERMES_CAN_SOURCE_TWAI
  // The TWAI interrupt puts frames straight on the queue; no source task needed.
  if (!g->can.start({CONFIG_HERMES_CAN_TX_GPIO, CONFIG_HERMES_CAN_RX_GPIO, CONFIG_HERMES_CAN_BITRATE}, g_frames)) {
    ESP_LOGE(TAG, "no CAN: the pipeline runs but will get no frames");
  }
#else
  ESP_LOGW(TAG, "SIMULATED CAN BUS: these values are not from a car");
  // Source highest: it must never fall behind the bus. Wi-Fi runs on core 0, so the sender goes there.
  xTaskCreatePinnedToCore(source_task, "source", 4096, nullptr, 10, nullptr, 1);
#endif
  xTaskCreatePinnedToCore(process_task, "process", 6144, nullptr, 8, nullptr, 1);
  xTaskCreatePinnedToCore(send_task, "send", 4096, nullptr, 5, nullptr, 0);
  ESP_LOGI(TAG, "started: window %u ms, %u-byte packets", unsigned(param_default(1, 100.0f)),
           unsigned(param_default(2, 1200.0f)));
}

const Stats& stats() { return g_stats; }

const CanSource::Stats* can_stats() {
#if CONFIG_HERMES_CAN_SOURCE_TWAI
  return g ? &g->can.stats() : nullptr;
#else
  return nullptr;
#endif
}

}  // namespace hermes::pipeline
