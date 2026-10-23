#include <cstring>

#include <gtest/gtest.h>

#include "golden.h"
#include "packet.h"

namespace pk = hermes::packet;

TEST(Crc32, GoldenVectors) {
  auto cases = golden::load("crc32.json")["cases"];
  ASSERT_FALSE(cases.empty());
  for (const auto& c : cases) {
    auto in = golden::bytes(c["input_hex"]);
    EXPECT_EQ(pk::crc32(in.data(), in.size()), golden::u32(c["crc32"])) << c["name"];
  }
}

TEST(Crc32, CheckValue) {
  const char* s = "123456789";
  EXPECT_EQ(pk::crc32(reinterpret_cast<const uint8_t*>(s), std::strlen(s)), 0xCBF43926u);
}

TEST(Crc32, ContinuesAcrossCalls) {
  const auto* s = reinterpret_cast<const uint8_t*>("123456789");
  EXPECT_EQ(pk::crc32(s + 4, 5, pk::crc32(s, 4)), 0xCBF43926u);
}
