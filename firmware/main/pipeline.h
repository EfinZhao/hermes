// The running firmware: FreeRTOS tasks joined by queues.
//
//   source task ──frames──> process task ──packets──> send task ──> Link
//   (CAN ISR, or sim)       translator, LIVE stream,   one packet at a time
//                           packetizer per window
//
// No stage ever waits for the one after it. A full frame queue drops the new frame, and a full
// packet queue drops its oldest packet (FIFO, drop oldest), so a slow link never stalls CAN
// reception. Every drop is counted in Stats.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "link.h"
#include "sources/can_source.h"

namespace hermes::pipeline {

struct Stats {
  std::atomic<uint32_t> frames{0};          // frames from the source
  std::atomic<uint32_t> frames_dropped{0};  // frame queue full
  std::atomic<uint32_t> samples{0};         // samples out of the translator
  std::atomic<uint32_t> windows{0};         // batch windows closed
  std::atomic<uint32_t> packets{0};         // LIVE packets built
  std::atomic<uint32_t> packets_dropped{0}; // packet queue full: oldest dropped
  std::atomic<uint32_t> packets_sent{0};    // handed to the link
  std::atomic<uint32_t> packets_unsent{0};  // link down or refused: lost
};

// Starts the tasks (once). Packets go to `link`; with none they are built and counted only. Frames
// come from the CAN bus or the simulated bus, as chosen in menuconfig > hermes.
void start(Link* link);

const Stats& stats();

// The CAN source's counters, or nullptr when the simulated bus is in use.
const CanSource::Stats* can_stats();

}  // namespace hermes::pipeline
