#include <vector>

#include <gtest/gtest.h>

#include "link_loopback.h"
#include "packet.h"
#include "stream.h"

using hermes::LoopbackLink;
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
