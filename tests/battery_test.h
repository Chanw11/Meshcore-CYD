#pragma once

#include "../components/meshcore_ble_bridge/companion.h"
#include <cassert>

static void test_battery() {
  esphome::meshcore_ble_bridge::Companion radio;
  assert(radio.battery_percent(0) == -1);
  // Shared ownership never schedules a separate battery command.
  assert(!radio.next_shared(300000, false, false, false).len);
  uint8_t storage[11]{12, 0x68, 0x10};
  radio.receive(storage, sizeof(storage), 300001);
  assert(radio.battery_percent(300002) == 100);
  uint8_t stats[]{24, 0, 0xa6, 0x0e};
  radio.receive(stats, sizeof(stats), 300003);
  assert(radio.battery_mv(300004) == 3750 && radio.battery_percent(300004) == 50);
  stats[1] = 1;
  radio.receive(stats, sizeof(stats), 300005);
  radio.receive(storage, 2, 300006);
  assert(radio.battery_percent(900002) == 50 && radio.battery_percent(900003) == -1);

  uint32_t now = 910000;
  radio.can_receive = []() { return true; };
  auto expect = [&](unsigned code) {
    auto frame = radio.next(now += 150);
    assert(frame.len && frame.data[0] == code);
  };
  auto receive = [&](std::initializer_list<uint8_t> bytes) { radio.receive(bytes.begin(), bytes.size(), ++now); };
  expect(22);
  receive({13, 10, 40, 0});
  expect(1);
  uint8_t info[58]{5};
  radio.receive(info, sizeof(info), ++now);
  expect(5);
  receive({9, 1, 2, 3, 100});
  expect(4);
  receive({4});
  expect(10);
  receive({10});
  assert(!radio.next(now + 1000).len);
  now += 2000;
  expect(20);
  receive({0x83});
  assert(radio.busy());
  receive({12, 0, 0});
  assert(!radio.busy() && radio.battery_percent(now) == -1);
  expect(10);
  receive({10});
  assert(!radio.next(now + 5000).len);
}
