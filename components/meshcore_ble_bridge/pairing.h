#pragma once
#include <cstdint>
#include <cstdio>
#include <string>

namespace esphome::meshcore_ble_bridge {

struct Pairing {
  uint64_t address{};
  uint32_t pin{};
  uint32_t version{1};
  bool valid() const {
    return version == 1 && address && address < 0xffffffffffffULL && pin <= 999999;
  }
};

inline uint64_t parse_mac(const std::string &text) {
  if (text.size() != 12 && text.size() != 17) return 0;
  uint64_t value = 0;
  for (size_t i = 0; i < text.size(); ++i) {
    char c = text[i];
    if (text.size() == 17 && i % 3 == 2) {
      if ((c != ':' && c != '-') || c != text[2]) return 0;
      continue;
    }
    if (c >= 'a' && c <= 'f') c -= 32;
    int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    if (digit < 0) return 0;
    value = (value << 4) | unsigned(digit);
  }
  return value == 0xffffffffffffULL ? 0 : value;
}

inline std::string format_mac(uint64_t value) {
  char text[18]{};
  for (int i = 0; i < 6; ++i)
    snprintf(text + 3 * i, 4, i == 5 ? "%02X" : "%02X:", unsigned(value >> (40 - 8 * i)) & 255u);
  return text;
}

inline bool parse_pin(const char *text, uint32_t &out) {
  uint32_t value = 0;
  for (int i = 0; i < 6; ++i) {
    if (text[i] < '0' || text[i] > '9') return false;
    value = value * 10 + unsigned(text[i] - '0');
  }
  if (text[6]) return false;
  out = value;
  return true;
}

}  // namespace esphome::meshcore_ble_bridge
