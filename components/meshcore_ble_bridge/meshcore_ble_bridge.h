#pragma once

#include "esphome/components/ble_client/ble_client.h"
#include "esphome/components/socket/tcp_listener.h"
#include "esphome/core/component.h"
#include "esphome/core/hal.h"
#include "esphome/core/preferences.h"
#include "companion.h"
#include "pairing.h"

namespace esphome::meshcore_ble_bridge {

class MeshCoreBLEBridge final : public Component, public ble_client::BLEClientNode {
 public:
  void setup() override;
  void loop() override;
  void on_shutdown() override;
  // Apply the saved address after BLEClient::setup but before Wi-Fi can
  // hold up setup while the BLE tracker is running.
  float get_setup_priority() const override { return setup_priority::AFTER_BLUETOOTH - 1.0f; }

  void gattc_event_handler(esp_gattc_cb_event_t event, esp_gatt_if_t gattc_if,
                           esp_ble_gattc_cb_param_t *param) override;
  void gap_event_handler(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *param) override;

  void set_allow(const socket::Ipv4AllowEntry *entries, size_t count) {
    // Never install an empty allowlist (ESPHome treats it as unrestricted).
    if (count != 1 || entries[0].mask != UINT32_MAX) return;
    listener_.set_allow(entries, 1);
    const uint32_t ip = ntohl(entries[0].addr);
    if (valid_host(ip)) host_ = ip;
  }
  uint32_t host() const { return host_; }
  void set_port(uint16_t port) { link_.set_port(port); }
  void set_backoff(uint32_t ms) { initial_delay_ = next_delay_ = ms; }

  void set_default_pin(int pin) { yaml_.pin = pin < 0 ? UINT32_MAX : uint32_t(pin); }
  uint32_t passkey() const { return selected_.valid() ? selected_.pin : UINT32_MAX; }
  uint64_t companion_address() const { return selected_.address; }
  bool overridden() const { return overridden_; }
  bool stage_profile(uint64_t address, uint32_t pin, uint32_t ip, bool restore, bool card);
  bool commit_profile();
  uint64_t profile_address(unsigned index) const { return index < 4 ? addresses_[index] : 0; }
  bool profile_space(uint64_t address) const { return profile_index_(address) < 4; }
  bool select_profile(unsigned index);
  bool forget_profile();
  bool configured() const { return selected_.valid() && (host_ || book_.active < 4); }
  const uint8_t *packet() const { return pending_.packet; }
  unsigned slot() const { return 2 * pending_index_ + pending_.slot; }
  int battery_percent() const { return ready_ ? radio_.battery_percent(millis()) : -1; }
  uint16_t battery_mv() const { return ready_ ? radio_.battery_mv(millis()) : 0; }
  bool bluetooth_on() const { return bluetooth_on_; }
  bool set_bluetooth(bool enabled);
  bool in_flight() const {
    return writing_ || ha_pending_ || !frame_.empty() || radio_.queued() || radio_.busy();
  }
  bool connecting() const { return handshake_; }
  bool ble_ready() const { return ready_; }
  bool tcp_connected() const { return link_.connected(); }
  void on_event(Companion::Observer callback) { radio_.observer = std::move(callback); }
  void can_receive(std::function<bool()> callback) { radio_.can_receive = std::move(callback); }
  bool local_ready() const { return ready_ && !tcp_connected() && !was_tcp_ && radio_.ready() && !radio_.busy() && !writing_; }
  bool pausing() const { return pause_pending_; }
  bool local_only() const { return local_only_; }
  bool set_local_only(bool value);
  bool send_text(const std::string &target, const std::string &body, uint32_t stamp) {
    if (ready_ && tcp_connected() && !local_only_)
      return radio_.send(target, body, stamp, millis(), true);
    return local_ready() && radio_.send(target, body, stamp, millis());
  }
  bool channels(const std::string &name = {}) {
    return ready_ && !pause_pending_ && (tcp_connected() || local_ready()) &&
           radio_.start_channels(name, millis());
  }
  bool leave(unsigned slot, const std::string &name) {
    return ready_ && !pause_pending_ && (tcp_connected() || local_ready()) &&
           radio_.start_leave(slot, name, millis());
  }
  bool waiting_for_ha(uint32_t now) const {
    return valid_host(host_) && !local_only_ && now - idle_since_ < 15000;
  }
  std::string progress() const {
    if (pause_pending_) return "Pausing HA";
    if (handshake_) return "Connecting BLE";
    if (!ready_) return {};
    if (!tcp_connected() && waiting_for_ha(millis()) && !radio_.ready())
      return "Waiting for HA";
    if (tcp_connected() && !radio_.channels_active() && !radio_.queued() && !radio_.sending()) return {};
    return radio_.progress();
  }
  uint32_t visible_channels() const { return radio_.visible_channels(); }
  bool scanning() const { return radio_.channels_active(); }
  bool rename(const std::string &name) { return local_ready() && radio_.rename(name); }
  int power_dbm() const { return radio_.power_dbm(); }
  int max_dbm() const { return radio_.max_dbm(); }
  bool set_power(int value) { return local_ready() && radio_.set_power(value); }
  bool refresh_directory() { return local_ready() && radio_.refresh(); }
  void takeover(int minutes);
  int remaining_seconds() const;

 protected:
  void close_tcp_();
  void reset_ble_();
  void retry_(const char *reason);
  void subscribe_();
  void read_command_();
  void write_command_(uint8_t *data, size_t len);
  void notification_(const uint8_t *data, size_t len);
  void send_reply_(const uint8_t *data, size_t len);

  socket::TcpListener listener_;
  socket::TcpClientLink link_;
  FrameReader frame_;
  Companion radio_;
  uint32_t idle_since_{}, pause_since_{};
  bool pause_pending_{};
  uint16_t ha_pending_{};
  bool local_only_{}, was_tcp_{}, ha_contacts_{};
  PhoneRelease release_;
  ESPPreferenceObject manual_release_, visible_pref_, pairing_pref_;
  struct Vault {
    uint8_t key[16]{}, packet[44]{};
    uint32_t slot{3};  // 0/1 alternate SD copies, 2 internal only, 3 YAML defaults
  } pending_;
  struct ProfileBook {
    Vault entries[4]{};
    uint64_t legacy_id{};
    uint32_t active{4};  // 4 = YAML defaults, 5 = explicitly unpaired
    uint32_t retained_host{};
  } book_;
  uint64_t addresses_[4]{};
  unsigned pending_index_{4};
  unsigned profile_index_(uint64_t address) const;
  bool save_book_(const ProfileBook &next);
  bool seal_(Vault &entry, Pairing pair, uint32_t ip);
  ESPPreferenceObject vault_pref_, book_pref_;
  Pairing yaml_, selected_;
  uint32_t host_{};
  socket::Ipv4AllowEntry allowed_host_{};
  bool overridden_{}, bluetooth_on_{true};
  uint32_t initial_delay_{3000}, next_delay_{3000};
  uint32_t retry_started_{0}, retry_delay_{0};
  uint32_t handshake_started_{0}, write_started_{0};
  uint16_t rx_{0}, tx_{0}, cccd_{0}, mtu_{23};
  bool initialized_{false}, handshake_{false}, authenticated_{false};
  bool verifying_{false}, subscribing_{false}, ready_{false}, writing_{false};
};

}  // namespace esphome::meshcore_ble_bridge
