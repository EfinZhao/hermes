// The running firmware: FreeRTOS tasks joined by queues.
//
//   source task ──frames──> process task ──packets──> send task ──> link (#11)
//   (CAN or sim)            translator, LIVE stream,   one packet at a time
//                           packetizer per window
//
// No stage ever waits for the one after it. A full frame queue drops the new frame, and a full
// packet queue drops its oldest packet (FIFO, drop oldest), so a slow link never stalls CAN
// reception. Every drop is counted in Stats.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace hermes::pipeline {

struct Stats {
  std::atomic<uint32_t> frames{0};          // frames from the source
  std::atomic<uint32_t> frames_dropped{0};  // frame queue full
  std::atomic<uint32_t> samples{0};         // samples out of the translator
  std::atomic<uint32_t> windows{0};         // batch windows closed
  std::atomic<uint32_t> packets{0};         // LIVE packets built
  std::atomic<uint32_t> packets_dropped{0}; // packet queue full: oldest dropped
  std::atomic<uint32_t> packets_sent{0};    // handed to the link
};

// Sends one packet; returns false if the link refused it. Until #11 the default only counts.
using SendFn = bool (*)(const uint8_t* packet, size_t len);

// Starts the tasks (once). The frames come from the simulated CAN bus until can_source (#12).
void start(SendFn send = nullptr);

const Stats& stats();

}  // namespace hermes::pipeline
