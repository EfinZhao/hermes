#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <vector>

#include <gtest/gtest.h>

#include "link_loopback.h"
#include "link_udp.h"
#include "packet.h"
#include "stream.h"

using hermes::LoopbackLink;
using hermes::UdpLink;
namespace pk = hermes::packet;

TEST(LoopbackLink, GivesPacketsBackInOrder) {
  LoopbackLink link;
  const uint8_t a[] = {1, 2, 3}, b[] = {4, 5};
  EXPECT_TRUE(link.send(a, 3));
  EXPECT_TRUE(link.send(b, 2));
  EXPECT_EQ(link.pending(), 2u);
  uint8_t buf[16];
  ASSERT_EQ(link.receive(buf, sizeof buf, 0), 3u);
  EXPECT_EQ(buf[2], 3);
  ASSERT_EQ(link.receive(buf, sizeof buf, 0), 2u);
  EXPECT_EQ(buf[0], 4);
  EXPECT_EQ(link.receive(buf, sizeof buf, 0), 0u);
}

TEST(LoopbackLink, RefusesWhenDownFullOrTooBig) {
  LoopbackLink link;
  const uint8_t p[] = {7};
  link.set_up(false);
  EXPECT_FALSE(link.up());
  EXPECT_FALSE(link.send(p, 1));
  link.set_up(true);
  for (size_t i = 0; i < LoopbackLink::kCapacity; ++i) EXPECT_TRUE(link.send(p, 1));
  EXPECT_FALSE(link.send(p, 1));  // full: the oldest is kept, the new one refused
  std::vector<uint8_t> big(LoopbackLink::kMaxPacketBytes + 1);
  uint8_t buf[4];
  link.receive(buf, sizeof buf, 0);
  EXPECT_FALSE(link.send(big.data(), big.size()));
}

TEST(LoopbackLink, PacketLargerThanTheBufferIsDropped) {
  LoopbackLink link;
  const uint8_t p[] = {1, 2, 3, 4};
  link.send(p, 4);
  link.send(p, 2);
  uint8_t buf[3];
  EXPECT_EQ(link.receive(buf, sizeof buf, 0), 0u);  // too long: gone
  EXPECT_EQ(link.receive(buf, sizeof buf, 0), 2u);  // the next one is fine
}

// A window of samples through the LIVE stream and a link, then decoded at the far end.
TEST(LoopbackLink, CarriesPacketsFromAStream) {
  hermes::Packetizer pz(20, 2);
  hermes::Sample buf[16];
  hermes::SampleStream live(hermes::StreamKind::kLive, pz, buf, 16);
  live.add({1000, 100, 8000.0f, 0});
  live.add({1010, 101, 85.0f, 0});
  LoopbackLink link;
  live.flush(0, [&](const uint8_t* p, size_t n) { EXPECT_TRUE(link.send(p, n)); });
  uint8_t packet[pk::kMaxPacketBytes];
  size_t n = link.receive(packet, sizeof packet, 0);
  pk::Header h{};
  ASSERT_EQ(pk::decode(packet, n, h), pk::Error::kOk);
  EXPECT_EQ(h.record_count, 2);
  EXPECT_EQ(pk::data_record(packet, 1).channel_id, 101);
  EXPECT_EQ(pk::data_record(packet, 1).dt_ms, 10);
}

// ---------------------------------------------------------------- UdpLink, over 127.0.0.1

namespace {

// A plain UDP socket on 127.0.0.1 standing in for the laptop's receiver.
struct Peer {
  int fd = socket(AF_INET, SOCK_DGRAM, 0);
  uint16_t port = 0;
  Peer() {
    timeval tv{1, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof a);
    socklen_t len = sizeof a;
    getsockname(fd, reinterpret_cast<sockaddr*>(&a), &len);
    port = ntohs(a.sin_port);
  }
  ~Peer() { close(fd); }
  std::vector<uint8_t> recv() {
    uint8_t buf[2000];
    ssize_t n = recvfrom(fd, buf, sizeof buf, 0, nullptr, nullptr);
    return n > 0 ? std::vector<uint8_t>(buf, buf + n) : std::vector<uint8_t>{};
  }
  void send_to(uint16_t to, const std::vector<uint8_t>& data) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons(to);
    sendto(fd, data.data(), data.size(), 0, reinterpret_cast<sockaddr*>(&a), sizeof a);
  }
};

}  // namespace

TEST(UdpLink, SendsOneDatagramPerPacket) {
  Peer peer;
  UdpLink link("127.0.0.1", peer.port);
  ASSERT_TRUE(link.open());
  EXPECT_FALSE(link.up());  // not until the network says so
  const uint8_t p[] = {0x48, 0x4d, 1, 2, 3};
  EXPECT_FALSE(link.send(p, sizeof p));
  link.set_up(true);
  ASSERT_TRUE(link.up());
  ASSERT_TRUE(link.send(p, sizeof p));
  EXPECT_EQ(peer.recv(), std::vector<uint8_t>(p, p + sizeof p));
}

TEST(UdpLink, ReceivesWhatIsSentToItsPort) {
  Peer peer;
  UdpLink link("127.0.0.1", peer.port);
  ASSERT_TRUE(link.open());
  ASSERT_NE(link.local_port(), 0);
  peer.send_to(link.local_port(), {9, 8, 7});
  uint8_t buf[16];
  ASSERT_EQ(link.receive(buf, sizeof buf, 1000), 3u);
  EXPECT_EQ(buf[0], 9);
}

TEST(UdpLink, ReceiveTimesOutAndDropsOversizedPackets) {
  Peer peer;
  UdpLink link("127.0.0.1", peer.port);
  ASSERT_TRUE(link.open());
  uint8_t buf[4];
  auto t0 = std::chrono::steady_clock::now();
  EXPECT_EQ(link.receive(buf, sizeof buf, 50), 0u);
  EXPECT_GE(std::chrono::steady_clock::now() - t0, std::chrono::milliseconds(45));
  peer.send_to(link.local_port(), {1, 2, 3, 4, 5});
  EXPECT_EQ(link.receive(buf, sizeof buf, 1000), 0u);  // 5 bytes don't fit in 4: dropped, not cut
  peer.send_to(link.local_port(), {1, 2});
  EXPECT_EQ(link.receive(buf, sizeof buf, 1000), 2u);
}

TEST(UdpLink, RejectsABadAddress) {
  UdpLink link("not.an.ip", 5005);
  EXPECT_FALSE(link.open());
  EXPECT_FALSE(link.up());
}
