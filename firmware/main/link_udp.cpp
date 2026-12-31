#include "link_udp.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstring>

namespace hermes {

UdpLink::UdpLink(const char* dest_ip, uint16_t dest_port, uint16_t local_port)
    : dest_port_(dest_port), local_port_(local_port) {
  std::strncpy(dest_ip_, dest_ip, sizeof dest_ip_ - 1);
  dest_ip_[sizeof dest_ip_ - 1] = '\0';
}

UdpLink::~UdpLink() {
  if (fd_ >= 0) close(fd_);
}

bool UdpLink::open() {
  if (fd_ >= 0) return true;
  in_addr addr{};
  if (inet_aton(dest_ip_, &addr) == 0) return false;
  dest_addr_ = addr.s_addr;
  int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (fd < 0) return false;
  int yes = 1;
  setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &yes, sizeof yes);  // allowed to send to 255.255.255.255
  sockaddr_in local{};
  local.sin_family = AF_INET;
  local.sin_addr.s_addr = htonl(INADDR_ANY);
  local.sin_port = htons(local_port_);
  if (bind(fd, reinterpret_cast<sockaddr*>(&local), sizeof local) != 0) {
    close(fd);
    return false;
  }
  fd_ = fd;
  return true;
}

bool UdpLink::send(const uint8_t* data, size_t len) {
  if (!up()) return false;
  sockaddr_in dest{};
  dest.sin_family = AF_INET;
  dest.sin_addr.s_addr = dest_addr_;
  dest.sin_port = htons(dest_port_);
  ssize_t sent = sendto(fd_, data, len, 0, reinterpret_cast<sockaddr*>(&dest), sizeof dest);
  if (sent != static_cast<ssize_t>(len)) {
    ++send_errors_;
    return false;
  }
  return true;
}

size_t UdpLink::receive(uint8_t* buf, size_t capacity, uint32_t timeout_ms) {
  if (fd_ < 0) return 0;
  fd_set ready;
  FD_ZERO(&ready);
  FD_SET(fd_, &ready);
  timeval tv{static_cast<decltype(tv.tv_sec)>(timeout_ms / 1000), static_cast<decltype(tv.tv_usec)>((timeout_ms % 1000) * 1000)};
  if (select(fd_ + 1, &ready, nullptr, nullptr, &tv) <= 0) return 0;
  // Read into our own full-size buffer, so a packet too big for `buf` is seen whole and dropped
  // rather than silently cut short.
  ssize_t n = recvfrom(fd_, rx_, sizeof rx_, 0, nullptr, nullptr);
  if (n <= 0 || static_cast<size_t>(n) > capacity) return 0;
  std::memcpy(buf, rx_, static_cast<size_t>(n));
  return static_cast<size_t>(n);
}

uint16_t UdpLink::local_port() const {
  if (fd_ < 0) return 0;
  sockaddr_in local{};
  socklen_t len = sizeof local;
  if (getsockname(fd_, reinterpret_cast<sockaddr*>(&local), &len) != 0) return 0;
  return ntohs(local.sin_port);
}

}  // namespace hermes
