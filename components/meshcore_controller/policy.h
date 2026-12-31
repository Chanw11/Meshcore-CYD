#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>

namespace esphome::meshcore_controller {
inline bool channel_key(const std::string &s) {
  if (s.size() < 2 || s.size() > 4 || s[0] != 'c' || (s[1] == '0' && s.size() > 2)) return false;
  int n = 0;
  for (size_t i = 1; i < s.size(); ++i) {
    if (s[i] < '0' || s[i] > '9') return false;
    n = n * 10 + s[i] - '0';
  }
  return n <= 255;
}
inline bool destination(const std::string &s) {
  return channel_key(s) || ((s.size() == 12 || s.size() == 64) &&
                            s.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos);
}
inline int budget(const std::string &target, const std::string &name) {
  if (!destination(target)) return 0;
  if (!channel_key(target)) return 160;
  return name.empty() ? 0 : std::max(0, 158 - int(name.size()));
}
inline bool quiet_time(int h, int start, int end) {
  return start < end ? h >= start && h < end : h >= start || h < end;
}
template <size_t N>
inline void copy_text(char (&out)[N], const std::string &s) {
  size_t n = std::min(s.size(), N - 1);
  while (n && n < s.size() && (s[n] & 0xC0) == 0x80) --n;
  memcpy(out, s.data(), n);
  out[n] = 0;
}

enum Alert { NONE, CHANNEL, STAR, MENTION, DIRECT_MSG, FAILURE };
struct Pulse {
  Alert alert{NONE};
  uint32_t since{}, length{}, period{1};
  Alert current(uint32_t now) const { return now - since < length ? alert : NONE; }
  void start(Alert a, uint32_t now, uint32_t unit, uint8_t pulses = 0) {
    if (a < current(now)) return;
    alert = a;
    since = now;
    period = std::max<uint32_t>(2u, a == MENTION || a == FAILURE ? unit / 2 : unit);
    length = period * (pulses ? pulses : (a == CHANNEL ? 2 : 3));
  }
  bool lit(uint32_t now) const { return current(now) != NONE && (now - since) % period < period / 2; }
};
struct Signal {
  int low{}, high{}, last{}, count{}, sum{};
  int samples[24]{};
  void add(int value) {
    low = count ? std::min(low, value) : value;
    high = count ? std::max(high, value) : value;
    samples[count++ % 24] = last = value;
    sum += value;
  }
};
}  // namespace esphome::meshcore_controller
