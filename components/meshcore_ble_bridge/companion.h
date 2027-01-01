#pragma once

#include "framing.h"
#include <algorithm>
#include <functional>
#include <string>

namespace esphome::meshcore_ble_bridge {

// Only display data crosses this interface. Never emit PINs, channel
// secrets, raw packets or remote CLI payloads.
struct RadioEvent {
  std::string kind, target, name, sender, body, status, info;
  int stamp{}, rssi{};
  float snr{-100};
};

struct RadioFrame {
  uint8_t data[FRAME_LIMIT]{};
  size_t len{};
};

// Single outstanding local command. TCP only takes control at a command boundary.
// See MeshCore/examples/companion_radio/MyMesh.cpp and docs/companion_protocol.md.
class Companion {
 public:
  using Observer = std::function<void(const RadioEvent &)>;
  Observer observer;
  using Encode = bool (*)(const uint8_t *, const uint8_t *, size_t, uint8_t *);
  Encode encode_channel{};
  std::function<bool()> can_receive;

  using Derive = bool (*)(const std::string &, uint8_t *);
  Derive derive_channel{};
  static bool hashtag(const std::string &name) {
    if (name.size() < 2 || name.size() > 31 || name.front() != '#') return false;
    for (size_t i = 1; i < name.size(); ++i) {
      const unsigned char ch = name[i];
      if (ch < 33 || ch > 126 || ch == '#') return false;
    }
    return true;
  }
  uint32_t visible_channels() const { return visible_; }
  uint16_t battery_mv(uint32_t now) const {
    return now - sample_at_ < 600000 ? millivolts_ : 0;
  }
  // The protocol reports voltage only. Approximate a single Li-ion cell
  // using a simple 3.3–4.2 V display scale. Hide implausible readings.
  int battery_percent(uint32_t now) const {
    const int mv = battery_mv(now);
    return mv >= 2500 && mv <= 4400 ? std::clamp((mv - 3300 + 4) / 9, 0, 100) : -1;
  }
  void restore_visible(uint32_t mask) { visible_ = mask; }

  // Require an explicit slot and verify the exact hashtag and key on the
  // radio before clearing it. A stale archive row cannot authorize a write.
  bool start_leave(unsigned slot, const std::string &name, uint32_t now) {
    if (!slot || slot >= MAX_SLOTS || name.empty() || !start_channels(name, now)) return false;
    leaving_ = true;
    cursor_ = slot;
    job_ = RECHECK;
    return true;
  }

  std::string progress() const {
    if (job_ == SCAN) {
      std::string s = join_.empty() ? "Reading slot " : "Joining: slot ";
      s += std::to_string(cursor_ + 1);
      if (capacity_) s += "/" + std::to_string(std::min(capacity_, MAX_SLOTS));
      return s;
    }
    if (job_ == RECHECK) return leaving_ ? "Checking channel" : "Checking free slot";
    if (job_ == WRITE_SLOT) return leaving_ ? "Leaving channel" : "Saving channel";
    if (job_ == READBACK) return leaving_ ? "Verifying removal" : "Verifying join";
    if (queued() || sending() || (staged_.len && (staged_.data[0] == 2 || staged_.data[0] == 3)))
      return sending() ? "Sending text" : "Waiting to send";
    if (!rename_.empty()) return "Updating name";
    if (requested_power_ != UNKNOWN) return "Updating power";
    if (phase_ == SLOTS) return "Reading slot " + std::to_string(slot_ + 1) + "/" + std::to_string(slots_);
    if (phase_ == CONTACTS) return "Reading contacts";
    if (phase_ != LIVE) return "Reading radio";
    return {};
  }
  bool channels_active() const { return job_ != IDLE; }
  bool channel_pending() const { return channels_active() && (pending_ == 31 || pending_ == 32); }
  bool start_channels(const std::string &name, uint32_t now) {
    if (busy() || queued() || (!name.empty() && (!hashtag(name) || !derive_channel ||
        !derive_channel(name, join_key_)))) return false;
    leaving_ = false;
    join_ = name;
    cursor_ = free_ = 0;
    job_ = SCAN;
    job_at_ = now;
    return true;
  }

  bool queued() const { return queued_count_ != 0; }
  bool sending() const { return pending_ == 2 || pending_ == 3; }
  bool owns_reply(const uint8_t *p, size_t n) const {
    if (!n || n > FRAME_LIMIT) return false;
    if (p[0] == 0x82 && n == 9 && awaiting_) return u32_(p + 1) == ack_id_;
    if (channel_pending())
      return p[0] == 1 || (pending_ == 31 && p[0] == 18 && n >= 34 && p[1] == cursor_) ||
             (pending_ == 32 && p[0] == 0);
    return sending() && (p[0] == 1 || (pending_ == 3 && p[0] == 0) ||
                         (pending_ == 2 && p[0] == 6 && n >= 10));
  }
  bool busy() const { return channels_active() || pending_ || staged_.len || phase_ == VERIFY; }
  bool ready() const { return phase_ == LIVE; }
  bool expired(uint32_t now) const { return pending_ && now - issued_ >= 15000; }
  bool replay_waiting() const { return count_ != 0; }
  const RadioFrame &oldest() const { return queue_[head_]; }
  void pop() {
    if (!count_) return;
    head_ = (head_ + 1) % DEPTH;
    --count_;
  }

  void reset() {
    if (channels_active()) finish_channels_("Interrupted - refresh");
    capacity_ = 0;
    // Keep the observed slot mask across BLE and TCP reconnects.
    while (queued()) discard_front_();
    memset(channel_keys_, 0, sizeof(channel_keys_));
    known_keys_ = 0;
    for (auto &echo : echoes_) echo.len = 0;
    if (pending_ == 2 || pending_ == 3 || (staged_.len && (staged_.data[0] == 2 || staged_.data[0] == 3)))
      outgoing_("unknown");
    if (!rename_.empty()) status_("unknown", "Name change unverified");
    if (requested_power_ != UNKNOWN) status_("unknown", "TX power unverified");
    power_ = maximum_ = requested_power_ = UNKNOWN;
    rename_.clear();
    pending_ = staged_.len = 0;
    phase_ = QUERY;
    time_ = slot_ = 0;
    more_ = true;
  }

  bool refresh() {
    if (!ready() || busy()) return false;
    reset();
    return true;
  }

  bool rename(const std::string &name) {
    if (!ready() || busy() || self_.empty() || name.empty() || name.size() > 31 ||
        name.find_first_not_of(' ') == std::string::npos ||
        std::any_of(name.begin(), name.end(), [](unsigned char c) { return c < 32 || c == 127; }))
      return false;
    rename_ = name;
    staged_.data[0] = 8;
    memcpy(staged_.data + 1, name.data(), name.size());
    staged_.len = 1 + name.size();
    return true;
  }

  int power_dbm() const { return power_; }
  int max_dbm() const { return maximum_; }
  bool set_power(int value) {
    if (!ready() || busy() || power_ == UNKNOWN || value < -9 || value > maximum_ || value == power_)
      return false;
    requested_power_ = value;
    staged_ = {{12, static_cast<uint8_t>(value)}, 2};
    return true;
  }

  bool send(const std::string &target, const std::string &body, uint32_t stamp, uint32_t now,
            bool shared = false) {
    if (channels_active()) return false;
    if (shared && queued_count_ == CAPACITY) return false;
    if (!shared && (!ready() || busy())) return false;
    if (target.empty() || body.empty() || body.find('\0') != std::string::npos)
      return false;
    if (!stamp && time_) stamp = time_ + (now - time_at_) / 1000;
    if (!stamp || stamp > 0x7fffffff) return false;
    const bool channel = target.size() >= 2 && target.size() <= 4 && target.front() == 'c';
    RadioFrame frame;
    auto *p = frame.data;
    size_t offset;
    if (channel) {
      if (self_.empty() || body.size() + self_.size() > 158) return false;
      int slot = 0;
      for (size_t i = 1; i < target.size(); ++i) {
        if (target[i] < '0' || target[i] > '9') return false;
        slot = slot * 10 + target[i] - '0';
      }
      if (slot > 255 || "c" + std::to_string(slot) != target) return false;
      if (slot < MAX_SLOTS && !(visible_ & (1u << slot))) return false;
      p[0] = 3;
      p[2] = slot;
      offset = 7;
    } else {
      if (shared) {
        // One local ACK slot. Do not overwrite a pending direct delivery.
        if (pending_ == 2) return false;
        for (unsigned i = 0; i < queued_count_; ++i)
          if (outbox_[(front_ + i) % CAPACITY].frame.data[0] == 2) return false;
      }
      if (awaiting_ || body.size() > 160 || (target.size() != 12 && target.size() != 64)) return false;
      for (size_t i = 0; i < target.size(); ++i) {
        unsigned char c = target[i];
        if (c >= 'A' && c <= 'F') c += 32;
        int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (v < 0) return false;
        if (i < 12) p[7 + i / 2] = i % 2 ? p[7 + i / 2] | v : v << 4;
      }
      p[0] = 2;
      p[2] = 0;
      offset = 13;
    }
    p[1] = 0;
    memcpy(p + 3, &stamp, 4);
    memcpy(p + offset, body.data(), body.size());
    frame.len = offset + body.size();
    if (shared) {
      auto &item = outbox_[(front_ + queued_count_) % CAPACITY];
      item = {frame, target, now};
      ++queued_count_;
      return true;
    }
    staged_ = frame;
    sent_ = outgoing_frame_(p, staged_.len);
    sent_.target = target;
    return true;
  }

  // TCP stays open. Dispatch at a complete HA command boundary only.
  // Never call next() in shared mode: HA owns directory and inbox reads.
  RadioFrame next_shared(uint32_t now, bool ha_pending, bool partial, bool writing) {
    if (ha_pending || partial || writing) return {};
    if (channels_active()) return next_channel_(now);
    if (!queued() || busy()) return {};
    auto &item = outbox_[front_];
    auto frame = item.frame;
    sent_ = outgoing_frame_(frame.data, frame.len);
    sent_.target = item.target;
    pending_ = frame.data[0];
    issued_ = now;
    pop_front_();
    return frame;
  }

  void tick(uint32_t now) {
    if (channels_active() && !pending_ && now - job_at_ > 15000)
      finish_channels_("Channel scan timed out");
    while (queued() && now - outbox_[front_].at >= 15000) discard_front_("Queue timed out");
    if (awaiting_ && now - ack_start_ >= ack_limit_) {
      awaiting_ = false;
      ack_.status = "unconfirmed";
      emit_(ack_);
    }
  }

  // Called only while there is no TCP session. Delay polling between frames to
  // let the storage worker catch up. Never issue SYNC before it accepts records.
  RadioFrame next(uint32_t now) {
    RadioFrame f;
    // Shorten the reply gap for startup reads and inbox catch-up only.
    // Keep normal pacing for writes, user scans and congested storage.
    const bool read = phase_ == QUERY || phase_ == START || phase_ == CLOCK ||
                      phase_ == SLOTS || (phase_ == LIVE && more_);
    const bool fast = read && !channels_active() && !staged_.len && can_receive && can_receive();
    if (pending_ || now - last_reply_ < (fast ? 40u : 100u)) return f;
    if (channels_active()) return next_channel_(now);
    if (staged_.len) {
      f = staged_;
      staged_.len = 0;
    } else {
      switch (phase_) {
        case QUERY: f = {{22, 3}, 2}; break;
        case START:
        case VERIFY: f = {{1, 0, 0, 0, 0, 0, 0, 0, 'C', 'Y', 'D'}, 11}; break;
        case CLOCK: f = {{5}, 1}; break;
        case SLOTS: f = {{31, slot_}, 2}; break;
        case CONTACTS: f = {{4}, 1}; break;
        case LIVE:
          if (!more_ && now - checked_ < 30000) {
            // Only use a quiet gap after draining the inbox. Shared mode
            // never enters next() and only observes HA's own requests.
            if (now - checked_ < 2000 || (battery_checked_ && now - battery_at_ < 120000)) return f;
            f = {{20}, 1};
            battery_checked_ = true;
            battery_at_ = now;
            break;
          }
          if (!can_receive || !can_receive()) return f;
          f = {{10}, 1};
          checked_ = now;
          more_ = false;
          break;
      }
    }
    pending_ = f.data[0];
    issued_ = now;
    return f;
  }

  void observe_send(const uint8_t *p, size_t n) {
    if (n && p[0] == 32 && channels_active() && !pending_)
      finish_channels_("HA edited channels - retry");
    if (n > FRAME_LIMIT || n < 8 || p[1] != 0 || (p[0] != 3 && (p[0] != 2 || n < 14))) return;
    RadioEvent e = outgoing_frame_(p, n);
    e.status = "submitted";
    if (!e.body.empty()) emit_(e);
  }

  void receive(const uint8_t *p, size_t n, uint32_t now) {
    if (!n || n > FRAME_LIMIT) return;
    const auto code = p[0];
    // Battery/storage reply or STATS_TYPE_CORE. Both encode mV as LE16.
    if ((code == 12 && n >= 3) || (code == 24 && n >= 4 && p[1] == 0)) {
      const auto *mv = p + (code == 12 ? 1 : 2);
      millivolts_ = mv[0] | (uint16_t(mv[1]) << 8);
      sample_at_ = now;
    }
    if (code == 0x83) more_ = true;
    if (code == 0x82 && n == 9 && awaiting_ && u32_(p + 1) == ack_id_) {
      awaiting_ = false;
      ack_.status = "delivered";
      ack_.info = std::to_string(u32_(p + 5)) + " ms";
      emit_(ack_);
    }
    if (code == 0x88 && n >= 4) {
      observe_repeat_(p + 3, n - 3, now);
      RadioEvent e;
      e.kind = "radio";
      e.status = "ble";
      e.snr = int8_t(p[1]) / 4.0f;
      e.rssi = int8_t(p[2]);
      const char *types[] = {"Request", "Response", "Text", "ACK", "Advert", "Channel", "Data", "Anon",
                             "Path", "Trace"};
      unsigned t = (p[3] >> 2) & 15;
      e.body = t < 10 ? types[t] : "Packet";
      emit_(e);
    }
    if (code == 3 || code == 0x8a) contact_(p, n);
    if (code == 13 && n >= 4) {
      capacity_ = p[3];
      if (capacity_ && capacity_ < MAX_SLOTS) visible_ &= (1u << capacity_) - 1;
    }
    if (code == 18 && n >= 34) {
      channel_(p);
      if (p[1] < MAX_SLOTS) {
        if (p[2]) visible_ |= 1u << p[1];
        else visible_ &= ~(1u << p[1]);
        known_keys_ &= ~(1u << p[1]);
        if (n == 50 && p[2]) {
          memcpy(channel_keys_[p[1]], p + 34, 16);
          known_keys_ |= 1u << p[1];
        }
      }
    }
    if (code == 9 && n >= 5) {
      uint32_t ts = u32_(p + 1);
      if (ts >= 1577836800U && ts <= 0x7fffffff) {
        time_ = ts;
        time_at_ = now;
      }
      if (ts >= 1577836800U && ts <= 0x7fffffff) {
        RadioEvent e;
        e.kind = "clock";
        e.stamp = ts;
        emit_(e);
      }
    }
    if (code == 5 && n >= 58) {
      power_ = int8_t(p[2]);
      maximum_ = int8_t(p[3]);
      if (power_ < -9 || power_ > maximum_) power_ = maximum_ = UNKNOWN;
      self_ = text_(p + 58, n - 58);
      RadioEvent e;
      e.kind = "radio";
      e.status = "ble";
      e.name = self_;
      e.info = std::to_string(u32_(p + 48)) + " kHz  SF" + std::to_string(p[56]) +
               "  TX " + std::to_string(int8_t(p[2])) + " dBm";
      emit_(e);
    }
    bool msg = code == 7 || code == 8 || code == 16 || code == 17 || code == 27;
    if (msg && code != 27) incoming_(p, n);
    if (!pending_ || code >= 0x80) return;
    if (channel_pending()) {
      if (!owns_reply(p, n)) return;
      pending_ = 0;
      last_reply_ = job_at_ = now;
      channel_reply_(p, n);
      return;
    }
    // The bridge holds further TCP commands until this local request finishes.
    if (code != 1) {
      switch (pending_) {
        case 22: if (code != 13 || n < 4) return; break;
        case 20: if (code != 12 && code != 15) return; break;
        case 1: if (code != 5 || n < 58) return; break;
        case 5: if (code != 9 || n < 5) return; break;
        case 31: if (code != 18 || n < 34 || p[1] != slot_) return; break;
        case 4:
          if (code == 2 || code == 3) issued_ = now;
          if (code != 4) return;
          break;
        case 10: if (!msg && code != 10) return; break;
        case 2: if (code != 6 || n < 10) return; break;
        case 3:
        case 12:
        case 8: if (code != 0) return; break;
      }
    }
    auto cmd = pending_;
    pending_ = 0;
    last_reply_ = now;
    switch (cmd) {
      case 22:
        slots_ = code == 13 ? std::min<uint8_t>(p[3], MAX_SLOTS) : 8;
        phase_ = START;
        break;
      case 1:
        if (phase_ == VERIFY) {
          if (requested_power_ != UNKNOWN) {
            if (code == 5 && power_ == requested_power_) status_("verified", "TX power verified");
            else {
              power_ = maximum_ = UNKNOWN;
              status_("unknown", "TX power unverified");
            }
            requested_power_ = UNKNOWN;
          } else if (code == 5 && self_ == rename_) status_("verified", "Radio name verified");
          else status_("unknown", "Name change unverified");
          rename_.clear();
          phase_ = LIVE;
        } else {
          if (code != 5) self_.clear();
          phase_ = CLOCK;
        }
        break;
      case 5:
        time_ = code == 9 && u32_(p + 1) >= 1577836800U ? u32_(p + 1) : 0;
        time_at_ = now;
        phase_ = slots_ ? SLOTS : CONTACTS;
        break;
      case 31:
        if (code == 1) channels_[slot_].clear();
        if (++slot_ >= slots_) phase_ = CONTACTS;
        break;
      case 4: phase_ = LIVE; break;
      case 10:
        if (msg) {
          if (count_ == DEPTH) pop();
          auto &frame = queue_[(head_ + count_++) % DEPTH];
          memcpy(frame.data, p, n);
          frame.len = n;
          more_ = true;
        }
        break;
      case 12:
      case 8:
        if (code == 0) phase_ = VERIFY;
        else {
          status_("failed", cmd == 8 ? "Radio rejected name" : "TX power rejected");
          requested_power_ = UNKNOWN;
          rename_.clear();
        }
        break;
      case 2:
      case 3:
        if (cmd == 3 && code == 0) remember_channel_(now);
        if (code == 1) {
          int reason = n > 1 ? p[1] : 0;
          if (reason == 2) sent_.info = cmd == 3 ? "Check channel on radio" : "Contact not found";
          else if (reason == 3) sent_.info = "Radio queue full";
          else if (reason == 6) sent_.info = "Invalid request";
          else sent_.info = "Radio error " + std::to_string(reason);
        }
        outgoing_(code == 1 ? "failed" : "accepted");
        if (code == 6 && u32_(p + 2)) {
          ack_ = sent_;
          awaiting_ = true;
          ack_id_ = u32_(p + 2);
          ack_start_ = now;
          ack_limit_ = std::clamp<uint32_t>(u32_(p + 6), 5000, 180000);
        }
        break;
    }
  }

 private:
  enum Phase { QUERY, START, CLOCK, SLOTS, CONTACTS, LIVE, VERIFY };
  static constexpr uint8_t DEPTH = 8, MAX_SLOTS = 32;
  enum Job { IDLE, SCAN, RECHECK, WRITE_SLOT, READBACK };
  Job job_{IDLE};
  bool leaving_{};
  std::string join_;
  uint8_t join_key_[16]{}, cursor_{}, free_{}, capacity_{};
  uint32_t job_at_{}, visible_{UINT32_MAX};

  void finish_channels_(const char *message, bool joined = false) {
    RadioEvent e;
    e.kind = joined ? (leaving_ ? "left" : "joined") : "status";
    e.body = message;
    if (joined) {
      e.target = "c" + std::to_string(cursor_);
      e.name = join_;
    }
    job_ = IDLE;
    leaving_ = false;
    join_.clear();
    memset(join_key_, 0, sizeof(join_key_));
    emit_(e);
  }

  RadioFrame next_channel_(uint32_t now) {
    RadioFrame f;
    if (pending_ || (job_ == SCAN && (now - last_reply_ < 80 || (can_receive && !can_receive())))) return f;
    f.data[0] = job_ == WRITE_SLOT ? 32 : 31;
    f.data[1] = cursor_;
    f.len = 2;
    if (job_ == WRITE_SLOT) {
      // RadioFrame is zero-initialized. A leave writes a blank name and key.
      if (!leaving_) {
        memcpy(f.data + 2, join_.data(), join_.size());
        memcpy(f.data + 34, join_key_, 16);
      }
      f.len = 50;
    }
    pending_ = f.data[0];
    issued_ = now;
    return f;
  }

  void scan_done_() {
    if (join_.empty()) return finish_channels_("Channels refreshed");
    if (!free_) return finish_channels_("No empty channel slot");
    cursor_ = free_;
    job_ = RECHECK;
  }

  void channel_reply_(const uint8_t *p, size_t n) {
    if (p[0] == 1) {
      // Some clients never query device capacity. An out-of-range read
      // ends that scan, but an error is never evidence of a writable slot.
      if (job_ == SCAN && !capacity_ && cursor_ && n >= 2 && p[1] == 2) {
        visible_ &= (1u << cursor_) - 1;
        return scan_done_();
      }
      return finish_channels_("Channel error - refresh");
    }
    if (job_ == WRITE_SLOT) {
      job_ = READBACK;
      return;
    }
    if (n != 50) return finish_channels_("Unsupported slot format");
    const auto name = text_(p + 2, 32);
    const bool empty = name.empty() && std::all_of(p + 34, p + 50, [](uint8_t v) { return v == 0; });
    const bool matches = name == join_ && !memcmp(p + 34, join_key_, 16);
    if (job_ == READBACK) {
      if (leaving_) return finish_channels_(empty ? "Left channel" : "Removal unverified", empty);
      if (matches) return finish_channels_("Channel joined", true);
      return finish_channels_("Join unverified - refresh");
    }
    if (job_ == RECHECK) {
      if (leaving_ && empty) return finish_channels_("Already empty", true);
      if (!cursor_ || (leaving_ ? !matches : !empty)) return finish_channels_("Slot changed - retry");
      job_ = WRITE_SLOT;
      return;
    }
    if (!join_.empty()) {
      if (matches) return finish_channels_("Already joined", true);
      if (name == join_ || !memcmp(p + 34, join_key_, 16)) return finish_channels_("Name or key in use");
      if (!free_ && cursor_ && empty) free_ = cursor_;
    }
    if (++cursor_ >= (capacity_ ? std::min(capacity_, MAX_SLOTS) : MAX_SLOTS)) scan_done_();
  }

  static constexpr int UNKNOWN = -128;
  int power_{UNKNOWN}, maximum_{UNKNOWN}, requested_power_{UNKNOWN};
  // Only match our own accepted channel sends. The radio's raw RX event
  // includes the flood path and the unchanged encrypted message bytes.
  struct Echo {
    RadioEvent message;
    uint32_t at{};
    uint8_t bytes[176]{};
    size_t len{};
  };
  Echo echoes_[3];
  unsigned next_echo_{};
  uint8_t channel_keys_[MAX_SLOTS][16]{};
  uint32_t known_keys_{};

  void remember_channel_(uint32_t now) {
    if (!encode_channel || sent_.target.empty() || self_.empty()) return;
    unsigned slot = 0;
    for (size_t i = 1; i < sent_.target.size(); ++i) slot = slot * 10 + sent_.target[i] - '0';
    if (slot >= MAX_SLOTS || !(known_keys_ & (1u << slot))) return;
    // MeshCore BaseChatMesh::sendGroupMessage, plain text type 0.
    uint8_t plain[176]{};
    std::string line = self_ + ": " + sent_.body;
    if (line.size() > 160) return;
    memcpy(plain, &sent_.stamp, 4);
    memcpy(plain + 5, line.data(), line.size());
    size_t len = (5 + line.size() + 15) & ~size_t(15);
    auto &echo = echoes_[next_echo_++ % 3];
    echo.len = 0;
    if (!encode_channel(channel_keys_[slot], plain, len, echo.bytes)) return;
    echo.at = now;
    echo.message = sent_;
    echo.len = len;
  }

  void observe_repeat_(const uint8_t *raw, size_t n, uint32_t now) {
    if (n < 2 || (raw[0] >> 2) != 5 || (raw[0] & 3) > 1) return;
    size_t pos = (raw[0] & 3) == 0 ? 5 : 1;  // optional transport codes
    if (pos >= n) return;
    const uint8_t path = raw[pos++];
    const unsigned hops = path & 63, width = 1 + (path >> 6);
    if (!hops || width > 3 || hops * width > 64) return;
    pos += hops * width + 3;  // channel identifier and two-byte MAC
    if (pos >= n) return;
    for (auto &echo : echoes_) {
      if (echo.len != n - pos || now - echo.at > 60000 ||
          memcmp(echo.bytes, raw + pos, echo.len)) continue;
      echo.len = 0;
      echo.message.status = "repeated";
      echo.message.info = std::to_string(hops) + " hops";
      emit_(echo.message);
      break;
    }
  }

  struct QueuedText { RadioFrame frame; std::string target; uint32_t at{}; };
  static constexpr unsigned CAPACITY = 3;
  QueuedText outbox_[CAPACITY];
  unsigned front_{}, queued_count_{};
  void pop_front_() {
    outbox_[front_] = {};
    front_ = (front_ + 1) % CAPACITY;
    --queued_count_;
  }
  void discard_front_(const char *reason = "Disconnected before send") {
    auto &item = outbox_[front_];
    auto event = outgoing_frame_(item.frame.data, item.frame.len);
    event.target = item.target;
    event.status = "failed";
    event.info = reason;
    pop_front_();
    emit_(event);
  }
  RadioFrame staged_, queue_[DEPTH];
  uint8_t head_{}, count_{}, slot_{}, slots_{}, pending_{};
  Phase phase_{QUERY};
  bool more_{true}, awaiting_{};
  bool battery_checked_{};
  uint16_t millivolts_{};
  uint32_t sample_at_{}, battery_at_{};
  uint32_t issued_{}, last_reply_{}, checked_{}, time_{}, time_at_{}, ack_id_{}, ack_start_{}, ack_limit_{};
  RadioEvent sent_, ack_;
  std::string channels_[MAX_SLOTS], self_, rename_;

  static uint32_t u32_(const uint8_t *p) {
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
  }
  static std::string text_(const uint8_t *p, size_t n) {
    const char *s = reinterpret_cast<const char *>(p);
    return std::string(s, strnlen(s, n));
  }
  static std::string trim_(const std::string &text) {
    constexpr char spaces[] = " \t\n\r\f\v";
    size_t start = text.find_first_not_of(spaces);
    if (start == std::string::npos) return {};
    return text.substr(start, text.find_last_not_of(spaces) - start + 1);
  }
  static std::string hex_(const uint8_t *p, unsigned n, bool uppercase = false) {
    const char *digits = uppercase ? "0123456789ABCDEF" : "0123456789abcdef";
    std::string result;
    result.reserve(n * 2);
    while (n--) {
      result += digits[*p >> 4];
      result += digits[*p++ & 15];
    }
    return result;
  }
  void emit_(const RadioEvent &e) const { if (observer) observer(e); }
  void status_(const char *status, const char *body) const {
    RadioEvent e;
    e.kind = "status";
    e.status = status;
    e.body = body;
    emit_(e);
  }
  void outgoing_(const char *status) {
    sent_.status = status;
    emit_(sent_);
  }
  std::string channel_name_(uint8_t slot) const {
    if (slot < MAX_SLOTS && !channels_[slot].empty()) return channels_[slot];
    return slot ? "Channel " + std::to_string(slot) : "Public";
  }
  RadioEvent outgoing_frame_(const uint8_t *p, size_t n) const {
    RadioEvent e;
    e.kind = "message";
    e.sender = "Me";
    e.stamp = u32_(p + 3);
    e.target = p[0] == 3 ? "c" + std::to_string(p[2]) : hex_(p + 7, 6);
    e.name = p[0] == 3 ? channel_name_(p[2]) : e.target;
    size_t offset = p[0] == 3 ? 7 : 13;
    e.body = text_(p + offset, n - offset);
    return e;
  }
  void channel_(const uint8_t *p) {
    RadioEvent e;
    e.kind = "contact";
    e.target = "c" + std::to_string(p[1]);
    e.name = text_(p + 2, 32);
    if (p[1] < MAX_SLOTS) channels_[p[1]] = e.name;
    if (e.name.empty()) return;
    e.sender = "channel";
    e.info = "Slot " + std::to_string(p[1]);
    emit_(e);
  }
  void contact_(const uint8_t *p, size_t n) {
    if (n < 132) return;
    RadioEvent e;
    e.kind = "contact";
    e.target = hex_(p + 1, 32);
    e.name = text_(p + 100, 32);
    const char *kind[] = {"unknown", "companion", "repeater", "room", "sensor"};
    e.sender = p[33] < 5 ? kind[p[33]] : kind[0];
    e.info = p[0] == 0x8a ? "Discovered " : "";
    auto count = p[35] & 63;
    auto width = (p[35] >> 6) + 1;
    if (p[35] == 255) e.info += "Flood";
    else if (!count) e.info += "Direct";
    else if (width <= 3 && count * width <= 64) {
      e.info += "Path:";
      for (int i = 0; i < count; ++i) e.info += " " + hex_(p + 36 + i * width, width, true);
    }
    emit_(e);
  }
  void incoming_(const uint8_t *p, size_t n) const {
    bool channel = p[0] == 8 || p[0] == 17;
    bool v3 = p[0] == 16 || p[0] == 17;
    size_t base = v3 ? 4 : 1;
    size_t path = base + (channel ? 1 : 6);
    if (n <= path + 6) return;
    uint8_t type = p[path + 1];
    // Exclude remote CLI traffic and binary data.
    if (type != 0 && (channel || type != 2)) return;
    size_t offset = path + 6 + (type == 2 ? 4 : 0);
    if (n <= offset) return;
    RadioEvent e;
    e.kind = "message";
    e.status = "rx";
    e.stamp = u32_(p + path + 2);
    e.body = text_(p + offset, n - offset);
    if (e.body.empty()) return;
    if (channel) {
      e.target = "c" + std::to_string(p[base]);
      e.name = channel_name_(p[base]);
      auto split = e.body.find(": ");
      if (split > 0 && split <= 32 && split + 2 < e.body.size())
        e.sender = trim_(e.body.substr(0, split));
      if (!e.sender.empty()) e.body = trim_(e.body.substr(split + 2));
      else e.sender = "Unknown";
      if (e.body.empty()) return;
    } else {
      e.target = e.name = e.sender = hex_(p + base, 6);
    }
    e.info = p[path] == 255 ? "Direct" : "Hops " + std::to_string(p[path] & 63);
    if (v3) {
      e.snr = int8_t(p[1]) / 4.0f;
      e.info += "  SNR " + std::to_string(e.snr).substr(0, 5);
    }
    emit_(e);
  }
};
}  // namespace esphome::meshcore_ble_bridge
