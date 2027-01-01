// c++ -std=c++17 tests/bridge.cpp -o bridge-test
#include "../components/meshcore_ble_bridge/framing.h"
#include "../components/meshcore_ble_bridge/pairing.h"
#include "../components/meshcore_ble_bridge/companion.h"
#include "../components/meshcore_ble_bridge/discovery.h"
#include "battery_test.h"
#include <cassert>
#include <cstring>
#include <vector>

using namespace esphome::meshcore_ble_bridge;

static void test_discovery() {
  DiscoveryList radios;
  assert(!radios.observe(0, -50, "MeshCore", true));
  assert(!radios.observe(0xffffffffffffULL, -50, "MeshCore", true));
  assert(!radios.observe(1, -36, "Headphones", false));
  assert(radios.observe(1, -60, "MeshCore-Test", false));
  assert(radios.observe(2, -55, {}, true));
  assert(radios.observe(2, -49, "MESHCORE\n123", false));
  assert(radios.observe(1, -44, {}, false));
  assert(radios.count() == 2 && radios.at(1).address == 2);
  assert(std::string(radios.at(1).name) == "MESHCORE?123" && radios.at(1).rssi == -49);
  assert(std::string(radios.at(0).name) == "MeshCore-Test");
  for (unsigned i = 3; i <= DiscoveryList::LIMIT; ++i) assert(radios.observe(i, -60, "meshcore", false));
  assert(!radios.observe(99, -60, "meshcore", false));
  assert(radios.observe(1, -33, "MeshCore-0123456789012345678901234567890", false));
  assert(strlen(radios.at(0).name) == 29);
  radios.clear();
  assert(radios.count() == 0);
}

static void test_radio() {
  Companion radio;
  std::vector<RadioEvent> events;
  radio.observer = [&](const RadioEvent &e) { events.push_back(e); };
  bool space = false;
  radio.can_receive = [&]() { return space; };
  uint32_t now = 15000;
  auto expect = [&](int code) {
    now += 150;
    auto f = radio.next(now);
    assert(f.len && f.data[0] == code);
    assert(radio.busy() && !radio.next(now + 1).len);
    return f;
  };
  auto receive = [&](std::initializer_list<uint8_t> p) { radio.receive(p.begin(), p.size(), ++now); };
  auto self = [&](char name, int power = 12) {
    uint8_t info[59]{5, 1, uint8_t(power), 22};
    info[58] = name;
    size_t previous = events.size();
    radio.receive(info, sizeof(info), ++now);
    assert(events.at(previous).name == std::string(1, name));
  };
  assert(expect(22).data[1] == 3);
  receive({13, 10, 40, 2});
  expect(1);
  self('A');
  expect(5);
  receive({9, 1, 2, 3, 100});
  assert(events.back().kind == "clock" && events.back().stamp == 0x64030201);
  assert(expect(31).data[1] == 0);
  receive({1, 2});
  assert(expect(31).data[1] == 1);
  uint8_t channel[50]{18, 1, '#', 't', 'e', 's', 't'};
  memset(channel + 34, 'X', 16);
  radio.receive(channel, sizeof(channel), ++now);
  assert(events.back().name == "#test" && events.back().target == "c1");
  expect(4);
  receive({2, 1, 0, 0, 0});
  uint8_t contact[148]{3};
  contact[33] = 2;
  contact[35] = 0x42;
  contact[36] = 0xab;
  contact[38] = 0x65;
  contact[100] = 'R';
  radio.receive(contact, sizeof(contact), ++now);
  assert(events.back().sender == "repeater" && events.back().info == "Path: AB00 6500");
  assert(radio.busy());
  receive({4, 0, 0, 0, 0});
  assert(radio.ready() && !radio.busy() && !radio.next(now + 200).len);
  // A one-send handoff must allow submission before the first queue poll.
  assert(radio.send("c1", "Hello", 0, now));
  assert(radio.busy());
  const auto one = expect(3);
  assert(one.data[2] == 1 && one.len == 12 && !memcmp(one.data + 7, "Hello", 5));
  receive({0});
  assert(!radio.busy() && events.back().status == "accepted");
  assert(!radio.next(now + 200).len);
  space = true;
  expect(10);
  receive({0x88, 244, 150, 20});
  assert(radio.busy() && events.back().snr == -3 && events.back().rssi == -106);
  receive({17, 248, 0, 0, 1, 3, 0, 8, 7, 6, 5, ' ', 'T', ':', ' ', ' ', 'H', 'i', ' '});
  const auto &ch = events.back();
  assert(ch.name == "#test" && ch.sender == "T" && ch.body == "Hi" && ch.status == "rx");
  assert(ch.stamp == 0x05060708 && ch.snr == -2 && ch.target == "c1");
  assert(radio.replay_waiting() && radio.oldest().data[0] == 17);
  expect(10);
  receive({8, 0, 255, 0, 8, 7, 6, 5, 'U', ':', ' ', 'Y'});
  assert(events.back().name == "Public" && events.back().target == "c0");
  expect(10);
  receive({16, 4, 0, 0, 1, 2, 3, 4, 5, 6, 255, 2, 1, 2, 3, 4, 0, 0, 0, 0, 'Z'});
  assert(events.back().body == "Z" && events.back().target == "010203040506");
  expect(10);
  receive({10});
  assert(!radio.next(now + 200).len);
  receive({0x83});
  for (uint8_t i = 0; i < 9; ++i) {
    expect(10);
    receive({8, 0, 0, 0, i, 0, 0, 0, 'A'});
  }
  for (int i = 1; i <= 8; ++i) {
    assert(radio.replay_waiting() && radio.oldest().data[4] == i);
    radio.pop();
  }
  assert(!radio.replay_waiting());
  assert(!radio.send("c256", "Hello", 1, now) && !radio.send("c1", std::string(158, 'x'), 1, now));
  assert(radio.send("c1", "Hello", 0, now));
  auto f = expect(3);
  assert(f.data[2] == 1 && f.data[6] == 100 && f.len == 12);
  receive({0});
  assert(events.back().status == "accepted" && events.back().target == "c1");
  radio.observe_send(f.data, f.len);
  assert(events.back().status == "submitted" && events.back().body == "Hello");
  assert(radio.send("010203040506", "Hello", 55, now));
  f = expect(2);
  assert(f.data[7] == 1 && f.data[12] == 6 && f.data[3] == 55 && f.len == 18);
  receive({6, 1, 1, 2, 3, 4, 0, 0, 0, 0});
  receive({0x82, 1, 2, 3, 5, 8, 7, 6, 5});
  assert(events.back().status == "accepted");
  receive({0x82, 1, 2, 3, 4, 1, 0, 0, 0});
  assert(events.back().status == "delivered" && events.back().info == "1 ms");
  assert(radio.send("010203040506", "Again", 56, now));
  expect(2);
  receive({6, 1, 1, 2, 3, 4, 0, 0, 0, 0});
  assert(!radio.send("010203040506", "Blocked", 57, now));
  now += 5001;
  radio.tick(now);
  assert(events.back().status == "unconfirmed");
  assert(!radio.rename("") && !radio.rename("  ") && radio.rename("B"));
  assert(expect(8).data[1] == 'B');
  receive({0});
  assert(radio.busy());
  expect(1);
  self('B');
  assert(events.back().status == "verified");
  assert(radio.power_dbm() == 12 && radio.max_dbm() == 22);
  assert(!radio.set_power(-10) && !radio.set_power(23) && radio.set_power(-9));
  assert(expect(12).data[1] == 247);
  receive({0});
  assert(radio.busy() && !radio.set_power(2));
  expect(1);
  self('B', -9);
  assert(radio.power_dbm() == -9 && events.back().status == "verified");
  assert(radio.set_power(1));
  expect(12);
  receive({1, 6});
  assert(events.back().status == "failed" && radio.power_dbm() == -9);
  assert(radio.refresh());
  expect(22);
  assert(radio.expired(now + 15000));
  radio.reset();
  assert(!radio.busy() && !radio.ready());
  auto size = events.size();
  receive({16, 0, 0, 0});
  receive({17, 0, 0, 0, 0, 0, 0, 0});
  receive({7, 1, 2, 3, 4, 5, 6, 0, 1, 7, 8, 9, 0, 'X'});
  assert(events.size() == size);
  receive({8, 0, 255, 0, 8, 7, 6, 5, 'U', ':', ' ', 'Y'});
  assert(events.size() == size + 1 && !radio.replay_waiting());
}

static void test_shared_sends() {
  Companion radio;
  std::vector<RadioEvent> events;
  radio.observer = [&](const RadioEvent &e) { events.push_back(e); };
  // Test the packet matching boundary independently of ESP-IDF's AES driver.
  radio.encode_channel = [](const uint8_t *key, const uint8_t *plain, size_t n, uint8_t *out) {
    assert(key[0] == 42 && n == 16);
    memcpy(out, plain, n);
    return true;
  };
  uint8_t self[59]{5};
  self[58] = 'A';
  radio.receive(self, sizeof(self), 1);
  uint8_t channel[50]{18, 1, '#', 't', 'e', 's', 't'};
  channel[34] = 42;
  radio.receive(channel, sizeof(channel), 2);
  assert(radio.send("c1", "Hi", 123, 10, true));
  assert(radio.send("010203040506", "Hey", 124, 11, true));
  assert(!radio.send("010203040506", "Blocked", 125, 12, true));
  assert(radio.send("c1", "Bye", 126, 13, true));
  assert(!radio.send("c1", "Overflow", 127, 14, true));
  assert(!radio.next_shared(15, true, false, false).len);
  assert(!radio.next_shared(16, false, true, false).len);
  assert(!radio.next_shared(17, false, false, true).len);
  auto next = [&](uint32_t now) { return radio.next_shared(now, false, false, false); };
  assert(next(18).data[0] == 3 && radio.sending());
  assert(!next(19).len);
  uint8_t push[]{0x83}, ok[]{0}, dm[]{6, 0, 1, 2, 3, 4, 0, 0, 0, 0};
  assert(!radio.owns_reply(push, 1) && !radio.owns_reply(dm, sizeof(dm)));
  radio.receive(push, 1, 20);
  assert(radio.owns_reply(ok, 1));
  radio.receive(ok, 1, 21);
  assert(!radio.owns_reply(ok, 1) && events.back().status == "accepted");
  assert(next(22).data[0] == 2);
  assert(!radio.owns_reply(ok, 1) && radio.owns_reply(dm, sizeof(dm)));
  radio.receive(dm, sizeof(dm), 23);
  uint8_t raw[25]{0x88, 4, 150, 0x15, 1, 34, 0, 0, 0, 123, 0, 0, 0, 0, 'A', ':', ' ', 'H', 'i'};
  auto repeats = [&]() {
    return std::count_if(events.begin(), events.end(), [](const auto &e) { return e.status == "repeated"; });
  };
  raw[4] = 0;
  radio.receive(raw, sizeof(raw), 24);
  raw[4] = 1;
  raw[18] = 'o';
  radio.receive(raw, sizeof(raw), 25);
  assert(!repeats());
  raw[18] = 'i';
  radio.receive(raw, sizeof(raw), 26);
  radio.receive(raw, sizeof(raw), 27);
  assert(repeats() == 1);
  assert(next(28).data[0] == 3);
  uint8_t ack[]{0x82, 1, 2, 3, 4, 0, 0, 0, 0};
  assert(radio.owns_reply(ack, sizeof(ack)));
  radio.receive(ack, sizeof(ack), 29);
  assert(events.back().status == "delivered" && radio.sending());
  assert(!radio.owns_reply(ack, sizeof(ack)));
  radio.receive(ok, 1, 30);
  assert(!radio.sending() && !next(31).len);
  raw[9] = 126;
  memcpy(raw + 17, "Bye", 3);
  radio.receive(raw, sizeof(raw), 61031);
  assert(repeats() == 1);
  assert(radio.send("c1", "Expire", 125, 62000, true));
  radio.tick(77000);
  assert(events.back().status == "failed" && !next(77001).len);
  assert(events.back().info == "Queue timed out");
  assert(radio.send("c1", "Check", 125, 77002, true));
  assert(next(77003).len);
  uint8_t rejected[]{1, 2};
  radio.receive(rejected, 2, 77004);
  assert(events.back().status == "failed" && events.back().info == "Check channel on radio");
  assert(radio.send("c1", "Lost", 126, 78000, true));
  assert(next(78001).len);
  radio.reset();
  assert(events.back().status == "unknown" && !next(78002).len);
}

static void test_channel_jobs() {
  Companion radio;
  std::vector<RadioEvent> events;
  radio.observer = [&](const RadioEvent &e) { events.push_back(e); };
  radio.derive_channel = [](const std::string &tag, uint8_t *out) {
    assert(tag == "#1");
    memset(out, 42, 16);
    return true;
  };
  uint32_t now = 100;
  auto next = [&]() { return radio.next_shared(now += 100, false, false, false); };
  auto read = [&](int slot) {
    auto f = next();
    assert(f.len == 2 && f.data[0] == 31 && f.data[1] == slot);
    assert(!next().len && radio.channel_pending());
    uint8_t push[]{0x83}, other[]{0};
    assert(!radio.owns_reply(push, 1) && !radio.owns_reply(other, 1));
    radio.receive(push, 1, now);
  };
  auto reply = [&](int slot, const char *name, int key) {
    uint8_t p[50]{18};
    p[1] = slot;
    strcpy(reinterpret_cast<char *>(p + 2), name);
    memset(p + 34, key, 16);
    assert(radio.owns_reply(p, sizeof(p)));
    radio.receive(p, sizeof(p), now);
  };
  auto scan = [&]() {
    assert(radio.start_channels("#1", now));
    assert(!radio.start_channels("#1", now));
    assert(radio.progress() == "Joining: slot 1/3");
    assert(!radio.next_shared(now, true, false, false).len);
    assert(!radio.next_shared(now, false, true, false).len);
    assert(!radio.next_shared(now, false, false, true).len);
    read(0);
    reply(0, "Public", 1);
    read(1);
    reply(1, "", 0);
    read(2);
  };
  uint8_t info[]{13, 12, 10, 3};
  radio.receive(info, sizeof(info), now);
  assert(!radio.start_channels("#", now) && !radio.start_channels("1", now));
  assert(!Companion::hashtag("#a b") && !Companion::hashtag("#" + std::string(31, 'x')));
  scan();
  reply(2, "#test", 2);
  assert(radio.visible_channels() == 5);
  read(1);
  reply(1, "", 0);
  auto write = next();
  assert(write.len == 50 && write.data[0] == 32 && write.data[1] == 1);
  assert(!memcmp(write.data + 2, "#1", 3));
  for (int i = 4; i < 34; ++i) assert(!write.data[i]);
  for (int i = 34; i < 50; ++i) assert(write.data[i] == 42);
  uint8_t ok[]{0};
  assert(radio.owns_reply(ok, 1));
  radio.receive(ok, 1, now);
  read(1);
  reply(1, "#1", 42);
  assert(events.back().kind == "joined" && events.back().target == "c1" && radio.visible_channels() == 7);
  assert(!radio.channels_active() && !next().len && !radio.owns_reply(ok, 1));
  scan();
  reply(2, "#1", 42);
  assert(events.back().body == "Already joined" && !next().len);
  scan();
  reply(2, "#test", 2);
  read(1);
  reply(1, "#other", 3);
  assert(!next().len && events.back().body == "Slot changed - retry");
  scan();
  reply(2, "#1", 3);
  assert(!next().len && events.back().body == "Name or key in use");
  scan();
  reply(2, "#test", 2);
  read(1);
  reply(1, "", 0);
  assert(next().data[0] == 32);
  radio.receive(ok, 1, now);
  read(1);
  reply(1, "#1", 41);
  assert(!next().len && events.back().body == "Join unverified - refresh");
  assert(!radio.start_leave(0, "#1", now));
  assert(!radio.start_leave(32, "#1", now));
  assert(!radio.start_leave(1, "Public", now));
  assert(radio.start_leave(1, "#1", now));
  assert(radio.progress() == "Checking channel");
  read(1);
  reply(1, "#other", 42);
  assert(!next().len && !radio.channels_active());
  assert(radio.start_leave(1, "#1", now));
  read(1);
  reply(1, "#1", 41);
  assert(!next().len && !radio.channels_active());
  assert(radio.start_leave(1, "#1", now));
  read(1);
  reply(1, "#1", 42);
  assert(radio.progress() == "Leaving channel");
  assert(!radio.next_shared(now, true, false, false).len);
  auto clear = next();
  assert(clear.len == 50 && clear.data[0] == 32 && clear.data[1] == 1);
  for (int i = 2; i < 50; ++i) assert(!clear.data[i]);
  radio.receive(ok, 1, now);
  assert(radio.progress() == "Verifying removal");
  read(1);
  reply(1, "", 0);
  assert(events.back().kind == "left" && events.back().target == "c1");
  assert(!radio.channels_active() && !(radio.visible_channels() & 2));
  radio.reset();
  assert(!(radio.visible_channels() & 2));
  radio.receive(info, sizeof(info), now);
  assert(radio.start_leave(1, "#1", now));
  read(1);
  reply(1, "", 0);
  assert(!next().len && events.back().body == "Already empty");
  assert(radio.start_channels("#1", now));
  read(0);
  reply(0, "", 0);  // Never allocate Public even when blank.
  read(1);
  reply(1, "", 7);  // Unnamed but provisioned.
  read(2);
  reply(2, "#other", 2);
  assert(!next().len && events.back().body == "No empty channel slot");
  assert(radio.start_channels("", now));
  for (int i = 0; i < 3; ++i) {
    read(i);
    reply(i, "", 0);
  }
  assert(!next().len && events.back().body == "Channels refreshed");
  assert(radio.start_channels("#1", now));
  uint8_t edit[]{32, 1};
  radio.observe_send(edit, 2);
  assert(!next().len && !radio.channels_active());
  assert(radio.start_channels("#1", now));
  radio.tick(now + 16000);
  assert(!radio.channels_active());
  radio.reset();
  assert(radio.start_channels("", now));
  auto local = radio.next(now += 150);
  assert(local.len == 2 && local.data[0] == 31);
  reply(0, "Public", 1);
  read(1);
  uint8_t end[]{1, 2};
  radio.receive(end, 2, now);
  assert(!radio.channels_active() && events.back().body == "Channels refreshed");
}

static void test_pairing() {
  const auto address = parse_mac("aA:00:03:b4:5C:6d");
  assert(address == 0xAA0003B45C6DULL);
  assert(parse_mac("AA0003B45C6D") == address);
  assert(parse_mac("AA-00-03-B4-5C-6D") == address);
  assert(format_mac(address) == "AA:00:03:B4:5C:6D");
  assert(!parse_mac("AA:00-03:B4:5C:6D") && !parse_mac("AA:00:03:B4:5C:6Z"));
  assert(!parse_mac("000000000000") && !parse_mac("FFFFFFFFFFFF"));
  assert(!parse_mac("12345") && !parse_mac(""));
  uint32_t host = 0;
  assert(parse_host("192.0.2.11", host) && host == 0xc000020bu);
  for (const char *bad : {"", "0.0.0.0", "127.0.0.1", "224.0.0.1", "192.168.2.256", "10.1.2",
                          "10.01.1.1", "10..1.3", "10.1.1.1/24", "1.2.3.4:80", "1.2.3.4."})
    assert(!parse_host(bad, host));
  assert(format_host(host) == "192.0.2.11");
  uint32_t value = 99;
  assert(parse_pin("000012", value) && value == 12);
  assert(!parse_pin("123", value) && !parse_pin("1234567", value) && !parse_pin("12345x", value));
  assert(value == 12);
  Pairing saved{address, value};
  assert(saved.valid() && !Pairing{}.valid());
  saved.pin = 1000000;
  assert(!saved.valid());
  saved.pin = 0;
  assert(saved.valid());
  saved.version++;
  assert(!saved.valid());
}

int main() {
  Companion startup;
  bool space = true;
  startup.can_receive = [&]() { return space; };
  assert(startup.next(150).data[0] == 22);
  assert(!startup.next(300).len);  // Never overlap reads.
  uint8_t capacity[]{13, 1, 20, 8};
  startup.receive(capacity, sizeof(capacity), 310);
  assert(!startup.next(349).len);
  space = false;
  assert(!startup.next(350).len);
  space = true;
  assert(startup.next(351).data[0] == 1);
  test_discovery();
  test_battery();
  test_pairing();
  test_channel_jobs();
  assert(!expects_reply(39, 4));
  assert(expects_reply(39, 36) && expects_reply(10, 1));
  test_shared_sends();
  test_radio();
  assert(pause_step(false, false, false, true, 0) == PauseStep::TAKE_CONTROL);
  assert(pause_step(true, true, true, true, 2) == PauseStep::WAIT);
  assert(pause_step(false, true, false, true, 10) == PauseStep::FINISH_FRAME);
  assert(pause_step(false, false, true, true, 14999) == PauseStep::WAIT);
  assert(pause_step(false, false, false, false, 100) == PauseStep::WAIT);
  assert(pause_step(false, false, true, true, 15000) == PauseStep::RECONNECT);
  assert(pause_step(false, false, false, true, 15000) == PauseStep::TAKE_CONTROL);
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
