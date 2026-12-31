// The car's CAN bus, read through the ESP32's TWAI controller in listen-only mode: it never
// transmits and never acknowledges a frame, so it cannot disturb the car (the bus needs another
// node, such as the ECU, to ACK). Each received frame is stamped with now_ms() in the interrupt and
// put on the pipeline's frame queue without waiting; frames that don't fit are counted.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "translator.h"

namespace hermes {

// Turns what a CAN driver reports into a CanFrame. False for frames the pipeline doesn't carry:
// remote frames (RTR, no data). Ids are masked to 11 or 29 bits; dlc is limited to 8.
bool make_can_frame(uint32_t id, bool extended, bool rtr, uint16_t dlc, const uint8_t* data, uint32_t t_ms,
                    CanFrame& out);

class CanSource {
 public:
  struct Config {
    int tx_gpio;       // the driver needs a TX pin, but listen-only never drives it
    int rx_gpio;
    uint32_t bitrate;  // must match the car's bus exactly, or only errors arrive
  };
  struct Stats {
    std::atomic<uint32_t> frames{0};         // put on the queue
    std::atomic<uint32_t> queue_full{0};     // dropped: the frame queue was full
    std::atomic<uint32_t> remote_frames{0};  // RTR frames, skipped
    std::atomic<uint32_t> bus_errors{0};     // error events (a wrong bitrate shows up here)
    std::atomic<uint32_t> state_changes{0};  // error-active/warning/passive changes
  };

  // Starts the controller and sends frames to `queue` (a FreeRTOS queue of CanFrame, passed as
  // void* so this header stays free of FreeRTOS). ESP32 only; false if the driver fails to start.
  bool start(const Config& config, void* queue);

  const Stats& stats() const { return stats_; }

 private:
  friend struct CanSourceIsr;  // the driver callbacks, in can_source.cpp

  void* node_ = nullptr;
  void* queue_ = nullptr;
  Stats stats_;
};

}  // namespace hermes
