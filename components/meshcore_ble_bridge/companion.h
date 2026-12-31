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
  std::function<bool()> can_receive;

  bool busy() const { return pending_ || staged_.len || phase_ == VERIFY; }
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

  bool send(const std::string &target, const std::string &body, uint32_t stamp, uint32_t now) {
    if (!ready() || busy() || target.empty() || body.empty() || body.find('\0') != std::string::npos)
      return false;
    if (!stamp && time_) stamp = time_ + (now - time_at_) / 1000;
    if (!stamp || stamp > 0x7fffffff) return false;
    const bool channel = target.size() >= 2 && target.size() <= 4 && target.front() == 'c';
    auto *p = staged_.data;
    size_t offset;
    if (channel) {
      if (self_.empty() || body.size() + self_.size() > 158) return false;
      int slot = 0;
      for (size_t i = 1; i < target.size(); ++i) {
        if (target[i] < '0' || target[i] > '9') return false;
        slot = slot * 10 + target[i] - '0';
      }
      if (slot > 255 || "c" + std::to_string(slot) != target) return false;
      p[0] = 3;
      p[2] = slot;
      offset = 7;
    } else {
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
    staged_.len = offset + body.size();
    sent_ = outgoing_frame_(p, staged_.len);
    sent_.target = target;
    return true;
  }

  void tick(uint32_t now) {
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
    if (pending_ || now - last_reply_ < 100) return f;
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
          if ((!more_ && now - checked_ < 30000) || !can_receive || !can_receive()) return f;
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
    if (n > FRAME_LIMIT || n < 8 || p[1] != 0 || (p[0] != 3 && (p[0] != 2 || n < 14))) return;
    RadioEvent e = outgoing_frame_(p, n);
    e.status = "submitted";
    if (!e.body.empty()) emit_(e);
  }

  void receive(const uint8_t *p, size_t n, uint32_t now) {
    if (!n || n > FRAME_LIMIT) return;
    const auto code = p[0];
    if (code == 0x83) more_ = true;
    if (code == 0x82 && n == 9 && awaiting_ && u32_(p + 1) == ack_id_) {
      awaiting_ = false;
      ack_.status = "delivered";
      ack_.info = std::to_string(u32_(p + 5)) + " ms";
      emit_(ack_);
    }
    if (code == 0x88 && n >= 4) {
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
    if (code == 18 && n >= 34) channel_(p);
    if (code == 9 && n >= 5) {
      uint32_t ts = u32_(p + 1);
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
    // A TCP request cannot be in flight here. Only a matching terminal reply
    // allows the listener to accept another session.
    if (code != 1) {
      switch (pending_) {
        case 22: if (code != 13 || n < 4) return; break;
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
  static constexpr int UNKNOWN = -128;
  int power_{UNKNOWN}, maximum_{UNKNOWN}, requested_power_{UNKNOWN};
  RadioFrame staged_, queue_[DEPTH];
  uint8_t head_{}, count_{}, slot_{}, slots_{}, pending_{};
  Phase phase_{QUERY};
  bool more_{true}, awaiting_{};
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
