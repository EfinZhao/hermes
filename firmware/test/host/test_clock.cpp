#include <chrono>
#include <thread>

#include <gtest/gtest.h>

#include "clock.h"

using hermes::elapsed_ms;
using hermes::ms_from_us;

constexpr uint64_t kWrapUs = (uint64_t{1} << 32) * 1000;  // when the u32 ms count wraps (49.7 days)

TEST(Clock, MsFromUsRoundsDown) {
  EXPECT_EQ(ms_from_us(0), 0u);
  EXPECT_EQ(ms_from_us(999), 0u);
  EXPECT_EQ(ms_from_us(1000), 1u);
  EXPECT_EQ(ms_from_us(1'999'999), 1999u);
}

TEST(Clock, MsFromUsWrapsAtU32) {
  EXPECT_EQ(ms_from_us(kWrapUs - 1000), 4294967295u);
  EXPECT_EQ(ms_from_us(kWrapUs), 0u);
  EXPECT_EQ(ms_from_us(kWrapUs + 5000), 5u);
}

TEST(Clock, ElapsedAcrossWrap) {
  EXPECT_EQ(elapsed_ms(100, 250), 150u);
  EXPECT_EQ(elapsed_ms(4294967290u, 10), 16u);
  EXPECT_EQ(elapsed_ms(ms_from_us(kWrapUs - 3000), ms_from_us(kWrapUs + 4000)), 7u);
}

TEST(Clock, NowStartsNearZeroAndAdvances) {
  uint32_t a = hermes::now_ms();
  EXPECT_LT(a, 60'000u);  // "boot" is program start on the host
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  uint32_t b = hermes::now_ms();
  EXPECT_GE(elapsed_ms(a, b), 20u);
  EXPECT_LT(elapsed_ms(a, b), 2000u);
}

TEST(Clock, NowNeverGoesBack) {
  uint32_t last = hermes::now_ms();
  for (int i = 0; i < 100000; ++i) {
    uint32_t t = hermes::now_ms();
    ASSERT_GE(t, last);
    last = t;
  }
}
