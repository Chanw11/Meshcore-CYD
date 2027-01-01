#pragma once

#include <cstdint>
#include <string_view>
#ifdef USE_ESP32
#include "meshcore_ble_bridge.h"
#include "esphome/components/esp32_ble_tracker/esp32_ble_tracker.h"
#endif

namespace esphome::meshcore_ble_bridge {

// Advertisements are hints. Never pair, persist or send a PIN based on one.
class DiscoveryList {
 public:
  struct Candidate {
    uint64_t address{};
    int rssi{};
    char name[30]{};
  };
  static constexpr unsigned LIMIT = 6;
  unsigned count() const { return count_; }
  const Candidate &at(unsigned index) const { return candidates_[index]; }
  void clear() { count_ = 0; }

  bool observe(uint64_t address, int rssi, std::string_view name, bool uart) {
    if (!address || address >= 0xffffffffffffULL) return false;
    unsigned index = 0;
    while (index < count_ && candidates_[index].address != address) ++index;
    if (index == count_) {
      if (index == LIMIT || (!uart && !mesh_name_(name))) return false;
      candidates_[index] = {};
      candidates_[index].address = address;
      ++count_;
    }
    auto &item = candidates_[index];
    item.rssi = rssi;
    if (name.empty() && !item.name[0]) name = "UART candidate";
    if (!name.empty()) {
      size_t n = 0;
      for (unsigned char ch : name) {
        if (n == sizeof(item.name) - 1) break;
        item.name[n++] = ch >= 32 && ch < 127 ? char(ch) : '?';
      }
      item.name[n] = 0;
    }
    return true;
  }

 protected:
  static bool mesh_name_(std::string_view name) {
    constexpr std::string_view brand = "meshcore";
    for (size_t i = 0; i + brand.size() <= name.size(); ++i) {
      size_t j = 0;
      while (j < brand.size() && (name[i + j] | 32) == brand[j]) ++j;
      if (j == brand.size()) return true;
    }
    return false;
  }
  Candidate candidates_[LIMIT]{};
  unsigned count_{};
};

#ifdef USE_ESP32
class CompanionDiscovery final : public DiscoveryList, public esp32_ble_tracker::ESPBTDeviceListener {
 public:
  const char *start(MeshCoreBLEBridge &bridge) {
    if (active()) return "Already scanning";
    if (!parent_) return "BLE tracker unavailable";
    if (!bridge.bluetooth_on()) return "Turn Bluetooth on";
    if (bridge.in_flight() || bridge.connecting()) return "Radio busy - retry";
    clear();
    bridge_ = &bridge;
    started_ = millis();
    // A connected peripheral normally stops advertising. The one-minute
    // release is a watchdog. Normal completion resumes after 12 seconds.
    resume_ = bridge.companion_address() && !bridge.remaining_seconds();
    if (resume_) bridge.takeover(1);
    // Request scan responses for radios that put their name in the response.
    previous_active_ = parent_->get_scan_active();
    scan_mode_(true);
    return nullptr;
  }
  bool active() const { return bridge_ != nullptr; }
  unsigned seconds() const {
    uint32_t elapsed = millis() - started_;
    return active() && elapsed < DURATION ? (DURATION - elapsed + 999) / 1000 : 0;
  }
  void tick() {
    if (active() && (!bridge_->bluetooth_on() || !seconds())) stop();
  }
  void stop() {
    if (!active()) return;
    scan_mode_(previous_active_);
    // Do not cancel a manual handoff or a new multi-minute release.
    int left = bridge_->remaining_seconds();
    if (resume_ && left > 0 && left <= 60) bridge_->takeover(0);
    bridge_ = nullptr;
  }
  bool parse_device(const esp32_ble_tracker::ESPBTDevice &device) override {
    if (!active()) return false;
    static const auto nus = esp32_ble_tracker::ESPBTUUID::from_raw("6E400001-B5A3-F393-E0A9-E50E24DCCA9E");
    bool uart = false;
    for (const auto &uuid : device.get_service_uuids())
      if (uuid == nus) uart = true;
    const auto name = device.get_name();
    const auto label = name.empty() ? std::string_view{} : std::string_view(name.c_str(), name.size());
    return observe(device.address_uint64(), device.get_rssi(), label, uart);
  }

 private:
  void scan_mode_(bool active_scan) {
    if (parent_->get_scan_active() == active_scan) return;
    parent_->set_scan_active(active_scan);
    if (parent_->scan_running()) {
      parent_->stop_scan();
      // Let the tracker restart once GATT disconnect has completed.
      parent_->set_scan_continuous(true);
    }
  }
  static constexpr uint32_t DURATION = 12000;
  MeshCoreBLEBridge *bridge_{};
  uint32_t started_{};
  bool resume_{}, previous_active_{};
};

inline CompanionDiscovery discovery;
#endif
}  // namespace esphome::meshcore_ble_bridge
