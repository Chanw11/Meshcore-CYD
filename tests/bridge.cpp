// c++ -std=c++17 tests/bridge.cpp -o bridge-test
#include "../components/meshcore_ble_bridge/framing.h"
#include <cassert>

using namespace esphome::meshcore_ble_bridge;

int main() {
  for (size_t n = 1; n <= FRAME_LIMIT; ++n) {
    uint8_t data[FRAME_LIMIT]{}, wire[HEADER_SIZE + FRAME_LIMIT]{};
    for (size_t i = 0; i < n; ++i)
      data[i] = static_cast<uint8_t>(i);
    assert(encode_reply(wire, n + 2, data, n) == 0);
    assert(encode_reply(wire, sizeof(wire), data, n) == n + 3);
    assert(wire[0] == '>' && wire[1] == n && wire[2] == 0);
    wire[0] = '<';
    FrameReader reader;
    for (size_t chunk = 1; chunk <= n + 3; ++chunk) {
      size_t offset = 0;
      while (reader.need()) {
        const size_t count = chunk < reader.need() ? chunk : reader.need();
        std::memcpy(reader.tail(), wire + offset, count);
        assert(reader.commit(count));
        offset += count;
      }
      assert(offset == n + 3 && reader.size() == n);
      assert(std::memcmp(reader.payload(), data, n) == 0);
      reader.reset();
      assert(reader.empty() && reader.need() == HEADER_SIZE);
    }
  }

  FrameReader reader;
  const uint8_t invalid[][3] = {{'>', 1, 0}, {'<', 0, 0}, {'<', 177, 0}, {'<', 1, 1}};
  for (auto &header : invalid) {
    std::memcpy(reader.tail(), header, 3);
    assert(!reader.commit(3));
    reader.reset();
  }
  assert(!reader.commit(4));
  assert(!usable_mtu(23) && !usable_mtu(178) && usable_mtu(179));
  assert(usable_mtu(247) && usable_mtu(517) && !usable_mtu(518));

  PhoneRelease release;
  constexpr uint32_t now = 0xfffff000;
  assert(!release.active());
  release.start(5, now);
  assert(release.active() && release.remaining(now) == 300);
  assert(release.remaining(now + 299999) == 1);
  assert(release.remaining(now + 300000) == 0);
  release.start(-1, now);
  assert(release.remaining(now + 3600000) == -1);
  release.start(0, now);
  assert(!release.active() && release.remaining(now) == 0);
}
