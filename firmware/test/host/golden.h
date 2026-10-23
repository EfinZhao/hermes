// Helpers for tests that read messaging/golden/*.json, the answer key shared with the Python codec.
#pragma once

#include <cstdint>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace golden {

inline nlohmann::json load(const std::string& name) {
  std::ifstream in(std::string(GOLDEN_DIR) + "/" + name);
  if (!in) throw std::runtime_error("cannot open golden file " + name);
  return nlohmann::json::parse(in);
}

inline std::vector<uint8_t> bytes(const std::string& hex) {
  std::vector<uint8_t> out;
  for (size_t i = 0; i + 1 < hex.size(); i += 2) out.push_back(static_cast<uint8_t>(std::stoul(hex.substr(i, 2), nullptr, 16)));
  return out;
}

// "0x766619f6" -> 0x766619f6
inline uint32_t u32(const nlohmann::json& hex) { return static_cast<uint32_t>(std::stoul(hex.get<std::string>(), nullptr, 16)); }

}  // namespace golden
