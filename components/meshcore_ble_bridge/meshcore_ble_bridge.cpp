// Derived from matthew73210/meshcore-ble-bridge db6bfde. See LICENSE.
#include "meshcore_ble_bridge.h"
#include "esphome/components/network/util.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include <algorithm>

namespace esphome::meshcore_ble_bridge {

static constexpr const char *TAG = "meshcore_bridge";
using esp32_ble_tracker::ESPBTUUID;

void MeshCoreBLEBridge::setup() {
  listener_.begin(TAG);
  link_.set_reconnect_interval(1000);
  link_.begin(TAG);
  manual_release_ = global_preferences->make_preference<bool>(0x4D435048);  // MCPH
  bool manual = false;
  if (manual_release_.load(&manual) && manual)
    takeover(-1);
  initialized_ = true;
}

void MeshCoreBLEBridge::on_shutdown() {
  initialized_ = false;
  takeover(-1);
}

void MeshCoreBLEBridge::close_tcp_() {
  listener_.close();
  link_.close();
  frame_.reset();
}

void MeshCoreBLEBridge::reset_ble_() {
  close_tcp_();
  handshake_ = authenticated_ = verifying_ = subscribing_ = ready_ = writing_ = false;
  mtu_ = 23;
  rx_ = tx_ = cccd_ = 0;
}

int MeshCoreBLEBridge::remaining_seconds() const { return release_.remaining(millis()); }

void MeshCoreBLEBridge::takeover(int minutes) {
  const bool manual = minutes < 0;
  if (initialized_ && manual != (remaining_seconds() < 0) && !manual_release_.save(&manual))
    ESP_LOGW(TAG, "Cannot persist phone release preference");
  release_.start(minutes, millis());
  reset_ble_();
  parent()->set_enabled(false);
  next_delay_ = initial_delay_;
  retry_delay_ = 0;
  if (!release_.active())
    parent()->set_enabled(true);
}

void MeshCoreBLEBridge::retry_(const char *reason) {
  reset_ble_();
  if (release_.active() || retry_delay_ != 0)
    return;
  ESP_LOGW(TAG, "%s; retry in %u s", reason, static_cast<unsigned>(next_delay_ / 1000));
  retry_started_ = millis();
  retry_delay_ = next_delay_;
  next_delay_ = std::min<uint32_t>(60000, next_delay_ * 2);
  parent()->set_enabled(false);
}

void MeshCoreBLEBridge::loop() {
  if (!initialized_)
    return;
  const uint32_t now = millis();
  if (release_.active()) {
    if (release_.remaining(now) == 0)
      takeover(0);
    return;
  }
  if (retry_delay_) {
    if (now - retry_started_ >= retry_delay_) {
      retry_delay_ = 0;
      parent()->set_enabled(true);
    }
    return;
  }
  if (handshake_ && now - handshake_started_ >= 30000)
    return retry_("BLE setup timeout");
  // Re-encrypting with an existing bond may skip the pairing-complete event.
  // Require a successful MITM-protected ATT read in that case. A saved key
  // alone is insufficient evidence of encryption on this connection.
  if (handshake_ && cccd_ && !authenticated_ && !verifying_ && now - handshake_started_ >= 5000) {
    verifying_ = true;
    if (esp_ble_gattc_read_char_descr(parent()->get_gattc_if(), parent()->get_conn_id(), cccd_,
                                      ESP_GATT_AUTH_REQ_MITM) != ESP_OK)
      return retry_("Cannot verify bonded link");
  }
  if (!ready_)
    return;
  if (!parent()->connected())
    return retry_("BLE no longer established");
  if (writing_ && now - write_started_ >= 10000)
    return retry_("GATT write timeout");
  if (!network::is_connected()) {
    if (link_.connected() || writing_)
      close_tcp_();
    else
      listener_.close();
    return;
  }
  if (!link_.connected()) {
    if (writing_)
      return;
    listener_.poll(link_, true);
    // Leave no listener backlog from which a second client could inherit control.
    if (link_.connected()) {
      listener_.close();
      frame_.reset();
    }
    return;
  }
  link_.flush_tx();
  if (!writing_ && link_.connected())
    read_command_();
}

void MeshCoreBLEBridge::read_command_() {
  // Two reads suffice for a coalesced header and payload. Partial reads resume next loop.
  for (unsigned part = 0; part < 2 && frame_.need(); ++part) {
    const auto count = link_.read(frame_.tail(), frame_.need());
    if (count <= 0) {
      if (!frame_.empty() && millis() - link_.last_io() > 10000)
        close_tcp_();
      return;
    }
    if (!frame_.commit(count)) {
      ESP_LOGW(TAG, "Invalid TCP frame");
      return close_tcp_();
    }
  }
  if (frame_.need())
    return;
  // The radio treats every BLE write as one command. Never split or retry.
  writing_ = true;
  write_started_ = millis();
  if (esp_ble_gattc_write_char(parent()->get_gattc_if(), parent()->get_conn_id(), rx_,
                               static_cast<uint16_t>(frame_.size()), frame_.payload(),
                               ESP_GATT_WRITE_TYPE_RSP, ESP_GATT_AUTH_REQ_MITM) != ESP_OK)
    retry_("GATT write rejected");
}

void MeshCoreBLEBridge::send_reply_(const uint8_t *data, size_t len) {
  if (!link_.connected())
    return;
  const auto n = encode_reply(link_.tx_tail(), link_.tx_free(), data, len);
  if (!n) {
    ESP_LOGW(TAG, "TCP client stalled or invalid notification");
    return close_tcp_();
  }
  link_.tx_commit(n);
  link_.flush_tx();
}

void MeshCoreBLEBridge::subscribe_() {
  if (!handshake_ || !authenticated_ || !cccd_ || verifying_ || subscribing_ || !usable_mtu(mtu_))
    return;
  // ESPHome holds the GATT cache until registration and writes the CCCD itself.
  subscribing_ = true;
  if (parent()->register_for_notify(tx_) != ESP_OK)
    retry_("NUS registration failed");
}

void MeshCoreBLEBridge::gap_event_handler(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *param) {
  if (event != ESP_GAP_BLE_AUTH_CMPL_EVT || !parent()->check_addr(param->ble_security.auth_cmpl.bd_addr))
    return;
  if (!param->ble_security.auth_cmpl.success)
    return retry_("BLE authentication failed");
  if (handshake_) {
    authenticated_ = true;
    subscribe_();
  }
}

void MeshCoreBLEBridge::gattc_event_handler(esp_gattc_cb_event_t event, esp_gatt_if_t,
                                            esp_ble_gattc_cb_param_t *param) {
  if (release_.active() || retry_delay_)
    return;
  switch (event) {
    case ESP_GATTC_CONNECT_EVT:
      reset_ble_();
      handshake_ = true;
      handshake_started_ = millis();
      if (esp_ble_set_encryption(parent()->get_remote_bda(), ESP_BLE_SEC_ENCRYPT_MITM) != ESP_OK)
        retry_("Could not initiate BLE encryption");
      break;
    case ESP_GATTC_OPEN_EVT:
      if (param->open.status != ESP_GATT_OK && param->open.status != ESP_GATT_ALREADY_OPEN)
        retry_("BLE open failed");
      break;
    case ESP_GATTC_DISCONNECT_EVT:
    case ESP_GATTC_CLOSE_EVT:
      retry_("BLE closed");
      break;
    case ESP_GATTC_CFG_MTU_EVT:
      // The parent initiates the single ATT exchange. Some IDF builds return a
      // usable negotiated value with a non-OK status (upstream issue #5).
      if (!usable_mtu(param->cfg_mtu.mtu))
        return retry_("MTU too small for a complete MeshCore frame");
      mtu_ = param->cfg_mtu.mtu;
      subscribe_();
      break;
    case ESP_GATTC_SEARCH_CMPL_EVT: {
      if (!handshake_ || param->search_cmpl.status != ESP_GATT_OK)
        return retry_("Service discovery failed");
      const auto service = ESPBTUUID::from_raw("6E400001-B5A3-F393-E0A9-E50E24DCCA9E");
      auto *rx = parent()->get_characteristic(service, ESPBTUUID::from_raw("6E400002-B5A3-F393-E0A9-E50E24DCCA9E"));
      auto *tx = parent()->get_characteristic(service, ESPBTUUID::from_raw("6E400003-B5A3-F393-E0A9-E50E24DCCA9E"));
      auto *cccd = tx ? parent()->get_config_descriptor(tx->handle) : nullptr;
      if (!rx || !tx || !cccd || !(rx->properties & ESP_GATT_CHAR_PROP_BIT_WRITE) ||
          !(tx->properties & ESP_GATT_CHAR_PROP_BIT_NOTIFY))
        return retry_("Nordic UART service incomplete");
      rx_ = rx->handle;
      tx_ = tx->handle;
      cccd_ = cccd->handle;
      subscribe_();
      break;
    }
    case ESP_GATTC_READ_DESCR_EVT:
      if (!verifying_ || param->read.handle != cccd_)
        break;
      if (param->read.status != ESP_GATT_OK)
        return retry_("Bonded link authentication failed");
      verifying_ = false;
      authenticated_ = true;
      subscribe_();
      break;
    case ESP_GATTC_REG_FOR_NOTIFY_EVT:
      if (param->reg_for_notify.handle == tx_ && param->reg_for_notify.status != ESP_GATT_OK)
        retry_("Notification registration failed");
      break;
    case ESP_GATTC_WRITE_DESCR_EVT:
      if (!subscribing_ || param->write.handle != cccd_)
        break;
      if (param->write.status != ESP_GATT_OK)
        return retry_("CCCD write failed");
      node_state = esp32_ble_tracker::ClientState::ESTABLISHED;
      subscribing_ = handshake_ = false;
      ready_ = true;
      next_delay_ = initial_delay_;
      ESP_LOGI(TAG, "Authenticated companion radio connected, MTU %u", mtu_);
      break;
    case ESP_GATTC_WRITE_CHAR_EVT:
      if (writing_ && param->write.handle == rx_) {
        if (param->write.status != ESP_GATT_OK)
          return retry_("GATT write failed");
        writing_ = false;
        frame_.reset();
      }
      break;
    case ESP_GATTC_NOTIFY_EVT:
      if (ready_ && param->notify.handle == tx_ && param->notify.conn_id == parent()->get_conn_id())
        send_reply_(param->notify.value, param->notify.value_len);
      break;
    default:
      break;
  }
}

}  // namespace esphome::meshcore_ble_bridge
