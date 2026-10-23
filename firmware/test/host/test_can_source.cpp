#include <gtest/gtest.h>

#include "sources/can_source.h"

using hermes::CanFrame;
using hermes::make_can_frame;

TEST(MakeCanFrame, CopiesAStandardFrame) {
  const uint8_t data[8] = {1, 2, 3, 4, 5, 6, 7, 8};
  CanFrame f;
  ASSERT_TRUE(make_can_frame(0x640, false, false, 8, data, 1234, f));
  EXPECT_EQ(f.id, 0x640u);
  EXPECT_FALSE(f.extended);
  EXPECT_EQ(f.dlc, 8);
  EXPECT_EQ(f.t_ms, 1234u);
  EXPECT_EQ(f.bus, 0);
  EXPECT_EQ(f.data[7], 8);
}

TEST(MakeCanFrame, SkipsRemoteFrames) {
  CanFrame f;
  EXPECT_FALSE(make_can_frame(0x640, false, true, 0, nullptr, 0, f));
}

TEST(MakeCanFrame, MasksIdsAndLimitsDlc) {
  const uint8_t data[8] = {9, 9, 9, 9, 9, 9, 9, 9};
  CanFrame f;
  ASSERT_TRUE(make_can_frame(0xFFFFFFFF, true, false, 15, data, 0, f));
  EXPECT_EQ(f.id, 0x1FFFFFFFu);
  EXPECT_TRUE(f.extended);
  EXPECT_EQ(f.dlc, 8);
  ASSERT_TRUE(make_can_frame(0xFFFF, false, false, 2, data, 0, f));
  EXPECT_EQ(f.id, 0x7FFu);
  EXPECT_EQ(f.data[1], 9);
  EXPECT_EQ(f.data[2], 0);  // bytes past dlc are zero, whatever the buffer held
}
