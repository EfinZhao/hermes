// The one interface a team implements for its radio. The firmware hands the link whole packets and
// takes whole packets back; how they travel (Wi-Fi UDP, LTE bridge, serial radio) is the link's
// business. Implementations here: UdpLink (link_udp.h) and LoopbackLink (link_loopback.h, for tests).
//
// A link carries datagrams: one send() is one packet, and receive() gives back one packet or none.
// A byte-stream radio (serial, TCP) needs framing on top, which is an open item.
#pragma once

#include <cstddef>
#include <cstdint>

namespace hermes {

class Link {
 public:
  virtual ~Link() = default;

  // True while packets can go out (e.g. Wi-Fi joined and has an address).
  virtual bool up() const = 0;

  // Sends one packet. False if the link is down or didn't take it; the caller counts it as lost.
  // Must not block for long: the send task calls it for every packet.
  virtual bool send(const uint8_t* data, size_t len) = 0;

  // Waits up to `timeout_ms` (0 = don't wait) for one incoming packet and copies it into `buf`.
  // Returns its length, or 0 if none came. A packet longer than `capacity` is dropped (returns 0).
  virtual size_t receive(uint8_t* buf, size_t capacity, uint32_t timeout_ms) = 0;
};

}  // namespace hermes
