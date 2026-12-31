// A Link over UDP: one packet per datagram to a fixed address, which is how the demo gets packets
// from the car's Wi-Fi to the laptop running tools/receiver. Plain BSD sockets, so the same code runs
// on the ESP32 (lwIP) and on a laptop (host tests).
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "link.h"

namespace hermes {

class UdpLink : public Link {
 public:
  static constexpr size_t kMaxDatagram = 1500;

  // `dest_ip` is dotted IPv4; "255.255.255.255" broadcasts to the local network, so the laptop's
  // address needn't be known (but broadcast Wi-Fi frames are never retried, so expect more loss).
  // `local_port` is where incoming packets (CONFIG, later) arrive; 0 picks any free port.
  UdpLink(const char* dest_ip, uint16_t dest_port, uint16_t local_port = 0);
  ~UdpLink() override;
  UdpLink(const UdpLink&) = delete;
  UdpLink& operator=(const UdpLink&) = delete;

  // Makes the socket. False if the address is not valid IPv4 or the socket can't be made or bound.
  bool open();

  // The network code calls this when the interface gets or loses its address.
  void set_up(bool up) { up_ = up; }
  bool up() const override { return up_ && fd_ >= 0; }

  bool send(const uint8_t* data, size_t len) override;
  size_t receive(uint8_t* buf, size_t capacity, uint32_t timeout_ms) override;

  uint16_t local_port() const;      // the port actually bound
  uint32_t send_errors() const { return send_errors_; }

 private:
  char dest_ip_[16];
  uint16_t dest_port_;
  uint16_t local_port_;
  int fd_ = -1;
  uint32_t dest_addr_ = 0;  // network byte order
  std::atomic<bool> up_{false};
  std::atomic<uint32_t> send_errors_{0};
  uint8_t rx_[kMaxDatagram];
};

}  // namespace hermes
