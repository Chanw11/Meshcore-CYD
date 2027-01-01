// Derived from matthew73210/meshcore-ble-bridge db6bfde. See LICENSE.
#include "meshcore_ble_bridge.h"
#include "esphome/components/meshcore_storage/profile_file.h"
#include "esphome/components/network/util.h"
#include "esphome/components/esp32_ble/ble.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include <algorithm>
#include <aes/esp_aes.h>
#include <psa/crypto.h>

namespace esphome::meshcore_ble_bridge {

static constexpr const char *TAG = "meshcore_bridge";
using esp32_ble_tracker::ESPBTUUID;

// The removable card gets only a nonce, ciphertext and authentication tag.
static bool crypt_profile(bool seal, uint8_t *key, uint8_t *packet, uint32_t *fields) {
  if (psa_crypto_init() != PSA_SUCCESS) return false;
  if (seal && (psa_generate_random(key, 16) != PSA_SUCCESS ||
               psa_generate_random(packet, 12) != PSA_SUCCESS)) return false;
  psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
  psa_set_key_type(&attr, PSA_KEY_TYPE_AES);
  psa_set_key_bits(&attr, 128);
  psa_set_key_usage_flags(&attr, PSA_KEY_USAGE_ENCRYPT | PSA_KEY_USAGE_DECRYPT);
  psa_set_key_algorithm(&attr, PSA_ALG_GCM);
  mbedtls_svc_key_id_t id{};
  auto result = psa_import_key(&attr, key, 16, &id);
  psa_reset_key_attributes(&attr);
  if (result != PSA_SUCCESS) return false;
  size_t length = 0;
  auto *plain = reinterpret_cast<uint8_t *>(fields);
  result = seal ? psa_aead_encrypt(id, PSA_ALG_GCM, packet, 12, nullptr, 0, plain, 16, packet + 12, 32, &length)
                : psa_aead_decrypt(id, PSA_ALG_GCM, packet, 12, nullptr, 0, packet + 12, 32, plain, 16, &length);
  psa_destroy_key(id);
  return result == PSA_SUCCESS && length == (seal ? 32 : 16);
}

// Avoid putting a raw BLE address in SD directory names. This identifier
// separates journals, it does not encrypt the chat archive.
static uint64_t archive_id(uint64_t address) {
  uint8_t digest[32];
  size_t size{};
  if (!address || psa_crypto_init() != PSA_SUCCESS ||
      psa_hash_compute(PSA_ALG_SHA_256, reinterpret_cast<const uint8_t *>(&address), sizeof(address),
                       digest, sizeof(digest), &size) != PSA_SUCCESS || size != sizeof(digest)) return 0;
  uint64_t id;
  memcpy(&id, digest, sizeof(id));
  return id;
}

void MeshCoreBLEBridge::setup() {
  // Encode only locally authored text with the authenticated companion's
  // channel material. No key or plaintext is sent to a logging interface.
  radio_.encode_channel = [](const uint8_t *key, const uint8_t *plain, size_t len, uint8_t *out) {
    esp_aes_context aes;
    esp_aes_init(&aes);
    bool ok = esp_aes_setkey(&aes, key, 128) == 0;
    for (size_t i = 0; ok && i < len; i += 16)
      ok = esp_aes_crypt_ecb(&aes, ESP_AES_ENCRYPT, plain + i, out + i) == 0;
    esp_aes_free(&aes);
    return ok;
  };
  radio_.derive_channel = [](const std::string &name, uint8_t *out) {
    uint8_t digest[32];
    size_t size = 0;
    if (psa_hash_compute(PSA_ALG_SHA_256, reinterpret_cast<const uint8_t *>(name.data()), name.size(),
                         digest, sizeof(digest), &size) != PSA_SUCCESS || size != sizeof(digest)) return false;
    memcpy(out, digest, 16);
    return true;
  };
  listener_.begin(TAG);
  link_.set_reconnect_interval(1000);
  link_.begin(TAG);
  yaml_.address = parent()->get_address();
  pairing_pref_ = global_preferences->make_preference<Pairing>(0x4D435052);
  vault_pref_ = global_preferences->make_preference<Vault>(0x4D435630);
  book_pref_ = global_preferences->make_preference<ProfileBook>(0x4D435631);
  if (!book_pref_.load(&book_)) {
    // Import without rewriting legacy preferences until the first confirmed edit.
    Pairing old{};
    if (vault_pref_.load(&book_.entries[0])) {
      if (book_.entries[0].slot != 3) book_.active = 0;
    } else if (pairing_pref_.load(&old) && old.valid() && seal_(book_.entries[0], old, host_)) {
      book_.active = 0;
    }
  }
  overridden_ = book_.active != 4;
  selected_ = overridden_ ? Pairing{} : yaml_;
  if (overridden_) host_ = book_.active == 5 && valid_host(book_.retained_host) ? book_.retained_host : 0;
  for (unsigned i = 0; i < 4; ++i) {
    Vault &entry = book_.entries[i];
    uint32_t fields[4]{};
    if (entry.slot > 2 || !crypt_profile(false, entry.key, entry.packet, fields) ||
        (fields[3] && !valid_host(fields[3]))) continue;
    Pairing pair{fields[0] | (uint64_t(fields[1]) << 32), fields[2]};
    if (!pair.valid()) continue;
    addresses_[i] = pair.address;
    if (book_.active == i) {
      selected_ = pair;
      host_ = fields[3];
    }
  }
  const uint64_t id = selected_.valid() ? archive_id(selected_.address) : 0;
  if (!book_.legacy_id) book_.legacy_id = id;
  meshcore_storage::archive_paths.select(id, book_.legacy_id);
  if (selected_.valid() && !id) {
    // Never put a radio's messages into the unpaired directory.
    selected_ = {};
    host_ = 0;
  }
  if (valid_host(host_)) {
    allowed_host_ = {htonl(host_), UINT32_MAX};
    listener_.set_allow(&allowed_host_, 1);
  }
  parent()->set_address(selected_.valid() ? selected_.address : 0);
  if (!selected_.valid()) parent()->set_enabled(false);
  visible_pref_ = global_preferences->make_preference<uint32_t>(0x4D435653);
  uint32_t visible;
  if (visible_pref_.load(&visible)) radio_.restore_visible(visible);
  manual_release_ = global_preferences->make_preference<bool>(0x4D435048);  // MCPH
  bool manual = false;
  if (manual_release_.load(&manual) && manual)
    takeover(-1);
  initialized_ = true;
}

unsigned MeshCoreBLEBridge::profile_index_(uint64_t address) const {
  unsigned vacant = 4;
  for (unsigned i = 0; i < 4; ++i) {
    if (address && addresses_[i] == address) return i;
    if (vacant == 4 && book_.entries[i].slot == 3) vacant = i;
  }
  return vacant;
}

bool MeshCoreBLEBridge::seal_(Vault &entry, Pairing pair, uint32_t ip) {
  if (!pair.valid() || (ip && !valid_host(ip))) return false;
  uint32_t fields[] = {uint32_t(pair.address), uint32_t(pair.address >> 32), pair.pin, ip};
  entry.slot = 2;
  return crypt_profile(true, entry.key, entry.packet, fields);
}

// Apply the pair atomically on restart, before any new BLE session.
bool MeshCoreBLEBridge::stage_profile(uint64_t address, uint32_t pin, uint32_t ip, bool restore, bool card) {
  pending_ = {};
  pending_index_ = restore ? 4 : profile_index_(address);
  if (restore) return true;
  if (pending_index_ >= 4 || !seal_(pending_, {address, pin}, ip)) return false;
  if (card) pending_.slot = unsigned(book_.entries[pending_index_].slot != 1);
  return true;
}

bool MeshCoreBLEBridge::commit_profile() {
  ProfileBook next = book_;
  next.active = pending_index_;
  if (pending_index_ < 4) next.entries[pending_index_] = pending_;
  else if (book_.active < 4) next.entries[book_.active] = {};
  return save_book_(next);
}

bool MeshCoreBLEBridge::select_profile(unsigned index) {
  if (!profile_address(index)) return false;
  ProfileBook next = book_;
  next.active = index;
  return save_book_(next);
}

bool MeshCoreBLEBridge::forget_profile() {
  ProfileBook next = book_;
  if (book_.active < 4) next.entries[book_.active] = {};
  else {
    unsigned index = profile_index_(selected_.address);
    if (index < 4) next.entries[index] = {};
  }
  next.active = 5;
  next.retained_host = host_;
  return save_book_(next);
}

bool MeshCoreBLEBridge::save_book_(const ProfileBook &next) {
  if (in_flight() || !book_pref_.save(&next) || !global_preferences->sync()) return false;
  // Clear migrated credentials only after the entire new book is committed.
  Pairing empty{};
  Vault blank{};
  pairing_pref_.save(&empty);
  vault_pref_.save(&blank);
  uint32_t unknown = UINT32_MAX;
  visible_pref_.save(&unknown);
  global_preferences->sync();
  return true;
}

bool MeshCoreBLEBridge::set_bluetooth(bool enabled) {
  if (enabled == bluetooth_on_) return true;
  if (!enabled && in_flight()) return false;
  bluetooth_on_ = enabled;
  retry_delay_ = 0;
  if (!enabled) {
    reset_ble_();
    parent()->set_enabled(false);
    esp32_ble::global_ble->disable();
  } else {
    esp32_ble::global_ble->enable();
    if (selected_.valid() && !release_.active()) parent()->set_enabled(true);
  }
  return true;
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
  radio_.reset();
  pause_pending_ = false;
  was_tcp_ = ha_contacts_ = false;
  ha_pending_ = 0;
  handshake_ = authenticated_ = verifying_ = subscribing_ = ready_ = writing_ = false;
  mtu_ = 23;
  rx_ = tx_ = cccd_ = 0;
}

bool MeshCoreBLEBridge::set_local_only(bool value) {
  // Reserve the next command boundary. Passive notifications can keep
  // last_io() fresh indefinitely, even with no HA command outstanding.
  if (value && (radio_.queued() || radio_.sending() || radio_.channels_active())) return false;
  if (value && !local_only_ && link_.connected()) {
    pause_pending_ = true;
    pause_since_ = millis();
  }
  if (!value) pause_pending_ = false;
  local_only_ = value;
  return true;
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
  if (selected_.valid() && bluetooth_on_ && !release_.active())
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
  radio_.tick(now);
  if (release_.active()) {
    if (release_.remaining(now) == 0)
      takeover(0);
    return;
  }
  if (!selected_.valid() || !bluetooth_on_ || !esp32_ble::global_ble->is_active()) return;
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
  if (radio_.expired(now)) return retry_("Local command timeout");
  if (pause_pending_) {
    // Stop taking new HA requests, finish any partial frame and drain replies.
    if (link_.connected()) {
      switch (pause_step(writing_, !frame_.empty(), ha_pending_ != 0, link_.flush_tx(), now - pause_since_)) {
        case PauseStep::RECONNECT:
          return retry_("Reconnecting BLE to isolate unfinished TCP request");
        case PauseStep::FINISH_FRAME:
          return read_command_();
        case PauseStep::WAIT:
          return;
        case PauseStep::TAKE_CONTROL:
          break;
      }
    }
    pause_pending_ = false;
  }
  const bool accept = valid_host(host_) && !local_only_ && network::is_connected();
  if (!accept && link_.connected()) close_tcp_();
  if (!accept) listener_.close();
  if (!link_.connected()) {
    if (was_tcp_) {
      if (radio_.sending() || radio_.channel_pending()) return;
      // Never let a delayed response from a lost session satisfy a local query.
      if (ha_pending_ || writing_) return retry_("TCP disconnected during command");
      was_tcp_ = false;
      frame_.reset();
      radio_.reset();
      idle_since_ = now;
    }
    if (writing_) return;
    if (accept && !radio_.busy()) listener_.poll(link_, true);
    // Leave no listener backlog from which a second client could inherit control.
    if (link_.connected()) {
      was_tcp_ = true;
      radio_.reset();
      listener_.close();
      frame_.reset();
    } else if (radio_.observer && (local_only_ || now - idle_since_ >= 15000)) {
      auto f = radio_.next(now);
      if (f.len) write_command_(f.data, f.len);
    }
    return;
  }
  link_.flush_tx();
  if (!link_.connected() || writing_ || radio_.sending() || radio_.channel_pending()) return;
  if (radio_.channels_active()) {
    auto f = radio_.next_shared(now, ha_pending_ != 0, !frame_.empty(), writing_);
    if (f.len) return write_command_(f.data, f.len);
    // Between slot reads, service TCP normally. Never start another
    // command while awaiting a local response.
  } else if (radio_.queued()) {
    auto text = radio_.next_shared(now, ha_pending_ != 0, !frame_.empty(), writing_);
    if (text.len) return write_command_(text.data, text.len);
    // Keep an incomplete frame moving, but leave new commands in the
    // TCP receive buffer until HA's outstanding replies are delivered.
    if (frame_.empty()) return;
  }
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
  auto *command = frame_.payload();
  if (command[0] == 10 && frame_.size() == 1 && radio_.replay_waiting()) {
    // Reply only to a normal queue request. Do not issue another consuming
    // command to the radio until all retained local frames have been served.
    const auto &oldest = radio_.oldest();
    if (link_.tx_free() < oldest.len + HEADER_SIZE) return;
    send_reply_(oldest.data, oldest.len);
    if (link_.connected()) radio_.pop();
    frame_.reset();
    return;
  }
  radio_.observe_send(command, frame_.size());
  if (command[0] == 4) ha_contacts_ = true;
  if (expects_reply(command[0], frame_.size())) ++ha_pending_;
  write_command_(command, frame_.size());
}

void MeshCoreBLEBridge::write_command_(uint8_t *data, size_t len) {
  // The radio treats every BLE write as one command. Never split or retry.
  writing_ = true;
  write_started_ = millis();
  if (esp_ble_gattc_write_char(parent()->get_gattc_if(), parent()->get_conn_id(), rx_,
                               static_cast<uint16_t>(len), data,
                               ESP_GATT_WRITE_TYPE_RSP, ESP_GATT_AUTH_REQ_MITM) != ESP_OK)
    retry_("GATT write rejected");
}

void MeshCoreBLEBridge::notification_(const uint8_t *data, size_t len) {
  if (!len || len > FRAME_LIMIT) return;
  const bool local_reply = radio_.owns_reply(data, len);
  const auto before = radio_.visible_channels();
  radio_.receive(data, len, millis());
  auto after = radio_.visible_channels();
  if (after != before) visible_pref_.save(&after);
  if (local_reply || !link_.connected()) return;
  const uint8_t code = data[0];
  if (pause_pending_ && code < 0x80) pause_since_ = millis();
  if (code < 0x80 && ha_pending_ && !(ha_contacts_ && (code == 2 || code == 3))) {
    --ha_pending_;
    if (code == 4 || code == 1) ha_contacts_ = false;
  }
  send_reply_(data, len);
  if (code == 5 && radio_.replay_waiting()) {
    const uint8_t waiting[] = {0x83};
    send_reply_(waiting, sizeof(waiting));
  }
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
  if (!bluetooth_on_ || release_.active() || event != ESP_GAP_BLE_AUTH_CMPL_EVT || !parent()->check_addr(param->ble_security.auth_cmpl.bd_addr))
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
  if (!bluetooth_on_ || release_.active() || retry_delay_)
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
      idle_since_ = millis();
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
        notification_(param->notify.value, param->notify.value_len);
      break;
    default:
      break;
  }
}

}  // namespace esphome::meshcore_ble_bridge
