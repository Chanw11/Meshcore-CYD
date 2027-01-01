#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace esphome::meshcore_ble_bridge {

// MeshCore BaseSerialInterface.h for the companion radio. meshcore_py accepts up to 300,
// but this radio drops writes longer than 176, and each NUS write is one command.
static constexpr size_t FRAME_LIMIT = 176;
static constexpr size_t HEADER_SIZE = 3;

inline bool usable_mtu(uint16_t mtu) { return mtu >= FRAME_LIMIT + 3 && mtu <= 517; }

// Self telemetry returns only push 0x8B. Remote telemetry also has a normal reply.
inline bool expects_reply(uint8_t command, size_t length) {
  return !(command == 39 && length == 4);
}

enum class PauseStep { TAKE_CONTROL, WAIT, FINISH_FRAME, RECONNECT };

inline PauseStep pause_step(bool writing, bool partial, bool pending, bool flushed, uint32_t elapsed) {
  if (!writing && !partial && !pending && flushed) return PauseStep::TAKE_CONTROL;
  if (elapsed >= 15000) return PauseStep::RECONNECT;
  if (partial && !writing) return PauseStep::FINISH_FRAME;
  return PauseStep::WAIT;
}

class FrameReader {
 public:
  // Read exactly one header or payload. Extra frames wait in the socket until
  // the current GATT write finishes, so no heap queue or command replay is needed.
  uint8_t *tail() { return bytes_ + used_; }
  size_t need() const { return (used_ < HEADER_SIZE ? HEADER_SIZE : HEADER_SIZE + size()) - used_; }
  size_t size() const { return bytes_[1] | (static_cast<size_t>(bytes_[2]) << 8); }
  uint8_t *payload() { return bytes_ + HEADER_SIZE; }
  bool empty() const { return used_ == 0; }
  void reset() { used_ = 0; }

  bool commit(size_t n) {
    if (n > need())
      return false;
    used_ += n;
    return used_ < HEADER_SIZE || (bytes_[0] == '<' && size() && size() <= FRAME_LIMIT);
  }

 protected:
  uint8_t bytes_[HEADER_SIZE + FRAME_LIMIT]{};
  size_t used_{0};
};

inline size_t encode_reply(uint8_t *dst, size_t room, const uint8_t *payload, size_t length) {
  if (length == 0 || length > FRAME_LIMIT || length + HEADER_SIZE > room)
    return 0;
  dst[0] = '>';
  dst[1] = static_cast<uint8_t>(length);
  dst[2] = static_cast<uint8_t>(length >> 8);
  std::memcpy(dst + HEADER_SIZE, payload, length);
  return length + HEADER_SIZE;
}

class PhoneRelease {
 public:
  void start(int minutes, uint32_t now) {
    started_ = now;
    manual_ = minutes < 0;
    duration_ = minutes > 0 ? static_cast<uint32_t>(minutes) * 60000U : 0;
  }
  int remaining(uint32_t now) const {
    if (manual_)
      return -1;
    const uint32_t elapsed = now - started_;
    return elapsed >= duration_ ? 0 : static_cast<int>((duration_ - elapsed + 999) / 1000);
  }
  bool active() const { return manual_ || duration_ != 0; }

 protected:
  bool manual_{false};
  uint32_t duration_{0}, started_{0};
};

}  // namespace esphome::meshcore_ble_bridge
