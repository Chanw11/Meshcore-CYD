#pragma once

#include "esphome/components/ble_client/ble_client.h"
#include "esphome/components/socket/tcp_listener.h"
#include "esphome/core/component.h"
#include "esphome/core/preferences.h"
#include "framing.h"

namespace esphome::meshcore_ble_bridge {

class MeshCoreBLEBridge final : public Component, public ble_client::BLEClientNode {
 public:
  void setup() override;
  void loop() override;
  void on_shutdown() override;
  float get_setup_priority() const override { return setup_priority::AFTER_WIFI; }

  void gattc_event_handler(esp_gattc_cb_event_t event, esp_gatt_if_t gattc_if,
                           esp_ble_gattc_cb_param_t *param) override;
  void gap_event_handler(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *param) override;

  void set_allow(const socket::Ipv4AllowEntry *entries, size_t count) { listener_.set_allow(entries, count); }
  void set_port(uint16_t port) { link_.set_port(port); }
  void set_backoff(uint32_t ms) { initial_delay_ = next_delay_ = ms; }

  bool connecting() const { return handshake_; }
  bool ble_ready() const { return ready_; }
  bool tcp_connected() const { return link_.connected(); }
  void takeover(int minutes);
  int remaining_seconds() const;

 protected:
  void close_tcp_();
  void reset_ble_();
  void retry_(const char *reason);
  void subscribe_();
  void read_command_();
  void send_reply_(const uint8_t *data, size_t len);

  socket::TcpListener listener_;
  socket::TcpClientLink link_;
  FrameReader frame_;
  PhoneRelease release_;
  ESPPreferenceObject manual_release_;
  uint32_t initial_delay_{3000}, next_delay_{3000};
  uint32_t retry_started_{0}, retry_delay_{0};
  uint32_t handshake_started_{0}, write_started_{0};
  uint16_t rx_{0}, tx_{0}, cccd_{0}, mtu_{23};
  bool initialized_{false}, handshake_{false}, authenticated_{false};
  bool verifying_{false}, subscribing_{false}, ready_{false}, writing_{false};
};

}  // namespace esphome::meshcore_ble_bridge
