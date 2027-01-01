#include "meshcore_controller.h"

#include <cmath>
#include <sys/time.h>

#include "esphome/components/wifi/wifi_component.h"

namespace esphome::meshcore_controller {
using namespace meshcore_storage;

void Controller::bind(bool display_ok, Archive &sd, Bridge &link, time::RealTimeClock &clock,
                      text::Text &custom, Outputs outputs, Inputs inputs, Settings settings,
                      Toggles toggles) {
  sd_ = &sd;
  link_ = &link;
  clock_ = &clock;
  custom_ = &custom;
  out_ = outputs;
  in_ = inputs;
  numbers_ = settings;
  toggles_ = toggles;
  link.can_receive([this]() { return sd_ && sd_->can_append(); });
  link.on_event([this](const meshcore_ble_bridge::RadioEvent &e) { on_wire_(e); });
  sd.on_record([this](const Record &r, bool live) { receive_(r, live); });
  if (!display_ok || !lv_display_get_default()) return;
  root_ = lv_screen_active();
  if (!root_) return;
  lv_obj_clean(root_);
  lv_obj_set_scrollable(root_, false);
  last_input_ = millis();
  font_pref_ = global_preferences->make_preference<uint8_t>(0x4D434653);
  if (!font_pref_.load(&font_size_) || font_size_ > 2) font_size_ = 1;
  pair_mac_ = link.companion_address();
  pair_ip_ = link.host();
  go_(link.configured() ? page_ : COMPANION);
}

void Controller::on_wire_(const meshcore_ble_bridge::RadioEvent &e) {
  if (e.kind == "clock" && e.stamp >= 1609459200 && !clock_->now().is_valid()) {
    timeval wall{e.stamp, 0};
    settimeofday(&wall, nullptr);
  }
  if (e.kind == "message") {
    message(e.target, e.name, e.sender, e.body, e.stamp, e.status, e.info, true);
  } else if (e.kind == "contact") {
    if (sd_->can_append()) contact(e.target, e.name, e.sender, e.info);
  } else if (e.kind == "left") {
    if (draft_key_ == e.target) draft_.clear();
    if (page_ == CHANNELS || page_ == CHATS || page_ == CONTACTS) refresh_();
    notice_(e.body);
  } else if (e.kind == "joined") {
    if (page_ == CHANNELS) {
      chat_ = {};
      copy_text(chat_.key, e.target);
      copy_text(chat_.name, e.name);
      go_(THREAD);
    }
    notice_(e.body);
  } else if (e.kind == "status") {
    if (page_ == CHANNELS || page_ == CHATS) pending_ = true;
    notice_(e.body);
  }
  if (e.kind == "radio" || e.rssi < 0 || e.snr > -100)
    radio(e.kind == "radio" ? e.name : "", -1, e.rssi, e.snr,
          e.kind == "radio" ? e.info : "", e.kind == "radio" ? e.body : "", e.target, true);
}

void Controller::message(const Str &target, const Str &name, const Str &sender, const Str &body, int stamp,
                         const Str &status, const Str &info, bool wire) {
  if (!sd_ || !destination(target) || body.empty()) return;
  Record r{};
  copy_text(r.key, target);
  copy_text(r.name, name);
  copy_text(r.sender, sender);
  copy_text(r.text, body);
  copy_text(r.meta, status + " " + info);
  r.ts = stamp >= 1609459200 ? stamp : (clock_->now().is_valid() ? clock_->timestamp_now() : 0);
  r.flags = channel_key(target) ? 0 : DIRECT;
  if (status == "rx")
    r.flags |= UNREAD;
  else if (status == "history")
    r.flags |= HISTORICAL;
  else
    r.flags |= OUTGOING;
  // Live and replayed receipts share an ID. Different send states remain distinct.
  Str identity = target.substr(0, 12) + "|" + std::to_string(stamp) + "|" +
                 (channel_key(target) ? sender : "") + "|" + body;
  if (r.flags & OUTGOING) identity += "|" + status;
  r.id = key_id(identity.c_str());
  // Show the latest local result even while the archive worker is busy.
  if (wire && (r.flags & OUTGOING) && !strcmp(sending_.key, r.key) &&
      !strcmp(sending_.text, r.text) && !strncmp(sending_.meta, "queued ", 7) &&
      (status == "accepted" || status == "failed" || status == "unknown")) {
    sending_ = r;
    if (page_ == THREAD && !offset_ && !strcmp(chat_.key, r.key)) {
      status_.clear();
      paint_ = true;
    }
  }
  // HA can use receipt time and a full DM key while the radio reports
  // sender time and a six-byte prefix. Pair these without matching across channels.
  const bool incoming = status == "rx";
  const bool mirrored = incoming || status == "submitted" || status == "sent";
  const Str key = target.substr(0, 12) + "|" + (incoming ? (channel_key(target) ? sender : "in") : "out") +
                  "|" + body;
  const uint32_t fingerprint = key_id(key.c_str());
  if (mirrored && mirrors_.paired(fingerprint, millis(), wire)) return;
  if (!sd_->append(r)) {
    notice_("Archive busy");
    return;
  }
  if (mirrored) mirrors_.remember(fingerprint, millis(), wire);
}

void Controller::contact(const Str &target, const Str &name, const Str &kind, const Str &info) {
  if (!sd_ || !destination(target)) return;
  Record r{};
  copy_text(r.key, target);
  copy_text(r.name, name);
  copy_text(r.sender, kind);
  copy_text(r.text, info);
  r.flags = CONTACT | (channel_key(target) ? 0 : DIRECT);
  r.ts = clock_->timestamp_now();
  r.id = key_id((target + "|" + name + "|" + kind + "|" + info).c_str());
  if (!sd_->append(r)) notice_("Contact queue full");
}

void Controller::radio(const Str &name, int battery, int rssi, float snr, const Str &info, const Str &packet,
                       const Str &channel, bool wire) {
  if (!wire) {
    heartbeat_ = millis();
    if (packet.empty() && !waiting_.empty()) {
      waiting_.clear();
      notice_(info.empty() ? "HA update received" : info.substr(0, 30));
    }
  }
  if (!name.empty()) node_ = name;
  if (battery >= 0) battery_ = battery;
  if (rssi < 0) {
    rssi_ = rssi;
    if (testing_ && (test_channel_.empty() || test_channel_ == channel)) signal_.add(rssi);
    if (!packet.empty() && clock_) {
      for (int i = 5; i > 0; --i) packet_[i] = std::move(packet_[i - 1]);
      packet_[0] = clock_->now().strftime("%I:%M:%S %p") + " " + packet.substr(0, 40) + " " +
                   channel.substr(0, 4) + "\nRSSI " + std::to_string(rssi) + " dBm   SNR " +
                   std::to_string(snr).substr(0, 5);
      if (page_ == PACKETS) paint_ = true;
    }
  }
  if (snr > -100) snr_ = snr;
  if (!info.empty()) info_ = info.substr(0, 384);
  if (rssi < 0 && sd_ && (!logged_ || millis() - logged_ >= 60000) && clock_->now().is_valid()) {
    Str line = "RSSI " + std::to_string(rssi);
    if (snr > -100) line += "  SNR " + std::to_string(snr).substr(0, 5);
    if (battery_ >= 0) line += "  Battery " + std::to_string(battery_) + "%";
    if (sd_->log_sample("statistics", line, clock_->timestamp_now())) logged_ = millis();
  }
  if (page_ == STATS || page_ == RADIO || page_ == ANTENNA) paint_ = true;
}

void Controller::read_all() {
  if (sd_ && sd_->mark_read()) {
    if (online()) request_("read");
    refresh_();
  } else notice_("Archive busy");
}

bool Controller::request_(const Str &op, const Str &target, const Str &body) {
  if (op == "send") {
    uint32_t ts = clock_->now().is_valid() ? clock_->timestamp_now() : 0;
    if (!link_->send_text(target, body, ts)) return false;
    notice_(link_->tcp_connected() ? "Queued for radio" : "Submitted to companion");
    return true;
  }
  if (op == "refresh" && !link_->tcp_connected()) {
    bool started = link_->refresh_directory();
    notice_(started ? "Reading companion directory" : "Wait for local BLE");
    return started;
  }
  if ((op == "antenna_start" || op == "antenna_stop") && !fresh_()) return receiving_();
  if (op != "read" && !fresh_()) {
    notice_("HA adapter unavailable");
    return false;
  }
  if (!online() || (op != "read" && (!link_->tcp_connected() || link_->remaining_seconds() != 0))) {
    notice_("Offline - not sent");
    return false;
  }
  uint32_t now = millis();
  if (op != "read") {
    if (last_op_ && now - last_op_ < 2000) {
      notice_("Please wait");
      return false;
    }
    last_op_ = now;
    waiting_ = op == "refresh" ? "HA: refresh contacts" : op == "history" ? "HA: import history" :
               op == "stats" ? "HA: read stats" : op == "path" ? "HA: discover route" :
               op == "trace" ? "HA: trace route" : op == "telemetry" ? "HA: telemetry" :
               op == "status" ? "HA: repeater info" : "HA: " + op;
    wait_at_ = now;
    notice_("Request sent to HA");
  }
  fire_homeassistant_event("esphome.meshcore_cyd", {{"op", op}, {"target", target}, {"body", body}});
  return true;
}

void Controller::receive_(const Record &r, bool live) {
  if (!live) {
    if (r.key[0]) {
      if (!reload_ && count_ < 4) {
        rows_[count_++] = r;
        if (page_ == THREAD && replaces_preview(sending_, r)) sending_ = {};
      }
      return;
    }
    loading_ = false;
    if (reload_) {
      refresh_();
      return;
    }
    if (page_ == THREAD && !offset_ && count_ && on(SCREEN) && !asleep_) {
      bool unread = false;
      for (int i = 0; i < count_; ++i) unread |= bool(rows_[i].flags & UNREAD);
      if (sd_->mark_read(chat_.key) && unread && online()) request_("read", chat_.key);
    }
    paint_ = true;
    return;
  }
  if (replaces_preview(sending_, r) && (page_ != THREAD || offset_ || strcmp(chat_.key, r.key))) sending_ = {};
  if (!(r.flags & (CONTACT | HISTORICAL))) {
    for (int i = 5; i > 0; --i) packet_[i] = std::move(packet_[i - 1]);
    packet_[0] = Str(r.sender) + "  " + r.meta;
    bool incoming = !(r.flags & OUTGOING);
    if (incoming) activity_.received(millis(), r.flags & DIRECT);
    else if (!strncmp(r.meta, "ack ", 4) || !strncmp(r.meta, "delivered ", 10)) ++activity_.acknowledgements;
    else if (!strncmp(r.meta, "failed ", 7)) ++activity_.failures;
    else if (!strncmp(r.meta, "accepted ", 9) || !strncmp(r.meta, "sent ", 5) ||
             !strncmp(r.meta, "submitted ", 10)) ++activity_.sent;
    if (page_ == ACTIVITY) paint_ = true;
    bool mention = !node_.empty() && Str(r.text).find(node_) != Str::npos;
    if (incoming && !(r.flags & MUTED)) {
      Alert a = mention ? MENTION : (r.flags & FAVORITE) ? STAR : (r.flags & DIRECT) ? DIRECT_MSG : CHANNEL;
      pulse_.start(a, millis(), value(SPEED), pulses_[a]);
      if (wake_message(quiet_(), on(r.flags & DIRECT ? WAKE_DM : WAKE_CH), mention, on(WAKE_MENTION))) {
        if (asleep_ || !on(SCREEN)) show_preview_(r);
        last_input_ = millis();
        toggles_[SCREEN]->turn_on();
      }
    } else if (!strncmp(r.meta, "failed", 6)) {
      notice_("Send failed");
      pulse_.start(FAILURE, millis(), value(SPEED), pulses_[FAILURE]);
    }
  }
  if (page_ == THREAD && !(r.flags & CONTACT) && !strcmp(chat_.key, r.key)) {
    if (is_receipt(r)) {
      // A receipt replaces a row. Never shift older pages or steal the scroll position.
      if (!offset_) pending_ = true;
    } else if ((r.flags & OUTGOING) && !offset_) {
      refresh_();
    } else if (offset_ || (list_ && lv_obj_get_scroll_bottom(list_) > 10)) {
      ++offset_;
      changed_ = true;
      notice_("New message - tap Latest");
    } else
      pending_ = true;
  } else if ((page_ == CHANNELS && channel_key(r.key)) || (page_ == CHATS && !(r.flags & CONTACT)) || (page_ == CONTACTS && (r.flags & CONTACT))) {
    pending_ = true;
  }
}

bool Controller::quiet_() {
  if (!on(QUIET)) return false;
  auto t = clock_->now();
  return !t.is_valid() || quiet_time(t.hour, value(START_HOUR), value(END_HOUR));
}

void Controller::update_light_(uint32_t now) {
  bool night = quiet_();
  float v = in_[0]->state;
  float target = value(BRIGHT);
  if (on(AUTO_LIGHT) && std::isfinite(v)) {
    float lo = value(MINIMUM), hi = std::max(lo, value(MAXIMUM));
    target = lo + (hi - lo) * std::clamp(1.f - v / 3.3f, 0.f, 1.f);
  }
  if (night) target = std::min(target, std::max(5.f, value(NIGHT)));
  level_ += std::clamp((on(SCREEN) ? target : 0) - level_, -6.f, 6.f);
  out_[0]->set_level(level_ / 100.f);

  uint32_t color = 0;
  float power = (night ? value(NIGHT) : value(LED_LEVEL)) / 100.f;
  Alert a = pulse_.current(now);
  if (a == FAILURE && on(ERRORS))
    color = pulse_.lit(now) ? colors_[a] : 0;
  else if (a && a != FAILURE && on(LED))
    color = pulse_.lit(now) ? colors_[a] : 0;
  else if (on(LED) && on(PERSIST) && sd_->alert_direct()) {
    color = colors_[DIRECT_MSG];
    power *= 0.5f - 0.5f * cosf((now % 4000) * 0.001570796f);
  } else if (on(LED) && on(PERSIST) && sd_->alert_channel()) {
    if (now % 8000 < 250) color = colors_[CHANNEL];
  } else if (on(ERRORS) && !sd_->mounted()) {
    if (now % 12000 < 600 && now % 12000 % 300 < 150) color = 0xff9700;
  } else if (on(LINK_ALERT) && !link_->ble_ready() && !link_->remaining_seconds()) {
    if (link_->connecting()) {
      color = 0x0040ff;
      power *= 0.5f - 0.5f * cosf((now % 3000) * 0.002094395f);
    } else if (now % 5000 < 450)
      color = 0xff5200;
  }
  if (page_ == HARDWARE) {
    color = now - test_at_ < 1300 ? test_rgb_ : 0;
    power = 0.20f;
  }
  for (int i = 1; i <= 3; i++) out_[i]->set_level(((color >> (24 - i * 8)) & 255) * power / 255.f);
}

void Controller::notice_(const Str &s) {
  status_ = s;
  notice_at_ = millis();
  if (bar_) header_();
}

void Controller::loop() {
  if (!sd_) return;
  uint32_t now = millis();
  if (back_hint_ && now - hint_at_ >= 100) {
    lv_obj_delete(back_hint_);
    back_hint_ = nullptr;
  }
  if (now - tick_ < (controls_ || touch_down_ || action_ ? 16u : 32u)) return;
  tick_ = now;
  if (!root_) {
    update_light_(now);
    return;
  }
  panel_gesture_(now);
  update_power_(now);
  if (tap_.take_back() && !preview_ && !asleep_ && !saving_profile_ && !action_) {
    if (tap_.from_edge() && bar_) {
      if (!back_hint_) {
        back_hint_ = lv_label_create(lv_layer_top());
        lv_label_set_text(back_hint_, LV_SYMBOL_LEFT);
        lv_obj_set_style_text_font(back_hint_, &lv_font_montserrat_16, 0);
        lv_obj_set_style_text_color(back_hint_, lv_color_hex(0), 0);
        lv_obj_set_style_bg_color(back_hint_, lv_color_hex(0xffffff), 0);
        lv_obj_set_style_bg_opa(back_hint_, LV_OPA_COVER, 0);
        lv_obj_set_style_pad_all(back_hint_, 9, 0);
        lv_obj_set_style_radius(back_hint_, 12, 0);
        lv_obj_set_clickable(back_hint_, false);
        lv_obj_align(back_hint_, LV_ALIGN_LEFT_MID, 2, 0);
      }
      hint_at_ = now;
    }
    if (controls_) close_controls_();
    else if (bar_) back_page_();
  }
  if (controls_) {
    if (!on(SCREEN) || page_ == LOCKED || page_ == CALIBRATE || !bar_) close_controls_();
    else update_controls_(now);
  }
  int sx, sy;
  if (tap_.take_swipe(sx, sy) && !controls_) swipe_(sx, sy);
  if (auto *result = sd_->take_result()) notice_(result);
  if (!waiting_.empty() && (now - wait_at_ > 20000 || !online())) {
    waiting_.clear();
    notice_("No HA reply - check HA");
  }
  if (channel_mask_ != link_->visible_channels()) {
    channel_mask_ = link_->visible_channels();
    if (page_ == CHATS || page_ == CHANNELS) {
      if (revealed_ >= 0) paint_ = true;
      revealed_ = -1;
      pending_ = true;
    }
  }
  if (bar_ && now - progress_at_ >= 140) {
    progress_at_ = now;
    header_();
  }
  if (preview_ && !touch_down_ && (now - preview_at_ >= 12000 || !on(SCREEN) || page_ == LOCKED ||
                                   page_ == CALIBRATE)) close_preview_();
  if (lv_display_get_inactive_time(nullptr) < 100) last_input_ = now;
  if (page_ != CALIBRATE && !asleep_ && on(SCREEN) && now - last_input_ > value(TIMEOUT_S) * 1000)
    toggles_[SCREEN]->turn_off();
  if (!on(SCREEN) && !asleep_) {
    asleep_ = true;
    shield_ = lv_obj_create(lv_layer_top());
    lv_obj_set_size(shield_, width_(), height_());
    lv_obj_set_style_bg_opa(shield_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(shield_, 0, 0);
    lv_obj_set_scrollable(shield_, false);
    lv_obj_add_event_cb(
        shield_,
        [](lv_event_t *e) {
          auto *self = static_cast<Controller *>(lv_event_get_user_data(e));
          self->toggles_[SCREEN]->turn_on();
        },
        LV_EVENT_RELEASED, this);
  }
  if (asleep_ && on(SCREEN)) {
    asleep_ = false;
    last_input_ = now;
    lv_obj_delete(shield_);
    if (page_ == THREAD && !offset_ && (!list_ || lv_obj_get_scroll_bottom(list_) <= 10)) refresh_();
  }
  if (now - light_at_ >= 40) {
    light_at_ = now;
    update_light_(now);
  }
  if (page_ == HARDWARE && readout_) {
    char buf[128];
    snprintf(buf, sizeof buf, "Touch %d, %d    Raw %d, %d\nLight %d mV    Heap %u KiB\nSD  %s", touch_x_,
             touch_y_, raw_x_, raw_y_, std::isfinite(in_[0]->state) ? int(in_[0]->state * 1000) : -1,
             unsigned(esp_get_free_heap_size() / 1024), sd_->status());
    Str text = buf;
    if (millis() - notice_at_ < 5000 && !status_.empty()) text = status_;
    if (sd_->progress()) text = Str(sd_->progress()) + Str(1 + now / 300 % 3, '.');
    if (strcmp(text.c_str(), lv_label_get_text(readout_))) lv_label_set_text(readout_, text.c_str());
  }
  if (drawn_dark_ != on(DARK_MODE) && !editor_) paint_ = true;
  if (action_) {
    int a = action_;
    action_ = 0;
    last_input_ = now;
    handle_(a);
    if (bar_) header_();
  }
  // Coalesce incoming bursts without waiting for the one-second diagnostics tick.
  if (pending_ && (page_ == CHATS || page_ == THREAD || page_ == CHANNELS) &&
      now - list_at_ >= 200 && !controls_ && !touch_down_ && !loading_ &&
      !link_->scanning() && revealed_ < 0 &&
      !(page_ == THREAD && list_ && lv_obj_get_scroll_bottom(list_) > 10)) {
    list_at_ = now;
    refresh_();
  }
  if (now - slow_ >= 1000) {
    slow_ = now;
    if (!online() || !link_->tcp_connected()) heartbeat_ = 0;
    activity_.advance(now);
    if (page_ == ACTIVITY) paint_ = true;
    if (testing_ && !receiving_()) {
      testing_ = false;
      notice_("Test interrupted - results in RAM");
    }
    if (mounted_ != sd_->mounted()) {
      mounted_ = sd_->mounted();
      pending_ = true;
    }
    const bool reading = page_ == THREAD && list_ && lv_obj_get_scroll_bottom(list_) > 10;
    if (pending_ && !pairing_editor_() && !link_->scanning() && revealed_ < 0 && !reading && !touch_down_ && !loading_ && page_ != COMPOSE &&
        page_ != SEARCH_EDIT && page_ != RENAME_EDIT) refresh_();
    if (bar_) header_();
    if (page_ == NETWORK || page_ == PHONE || page_ == ANTENNA || page_ == CARD ||
        page_ == RADIO || page_ == MESH) paint_ = true;
  }
  if (page_ == CALIBRATE && !calibration_required_ && !touch_down_ && now - calibration_activity_ > 45000) {
    go_(HARDWARE);
    notice_("Calibration timed out");
  }
  if (paint_ && !touch_down_ && !asleep_ && !controls_ &&
      (!loading_ || now - load_at_ >= 110 || !bar_)) {
    paint_ = false;
    draw_();
  }
}
}  // namespace esphome::meshcore_controller
