#pragma once
#include <cstdint>

namespace esphome::meshcore_controller {

// One continuous menu gesture, including short XPT2046 pressure dropouts.
// Track maximum excursion so dragging back to the origin cannot re-arm a tap.
class TapGuard {
 public:
  // Hold LVGL at the original contact until motion exceeds finger jitter.
  // A broken contact uses the tighter limit to reject a sliding re-touch.
  static constexpr int DRAG_PX = 13, PULL_PX = 16, EDGE_PX = 32;
  static constexpr uint32_t RELEASE_MS = 60, SETTLE_MS = 110, MIN_PRESS_MS = 16;

  void sample(int x, int y, uint32_t now) {
    if (!active_) {
      blocked_ = settling_ && now - ended_ < SETTLE_MS;
      pull_ok_ = !blocked_ && y >= 0 && y < 30;
      pull_ = pull_started_ = interrupted_ = false;
      swipe_ok_ = !blocked_;
      swipe_ = back_ = false;
      right_ok_ = !blocked_;
      settling_ = false;
      active_ = true;
      started_ = now;
      x_ = x;
      y_ = y;
      valid_ = false;
    }
    interrupted_ |= lifting_;
    lifting_ = false;
    int dx = x - x_, dy = y - y_;
    down_ = dy;
    if (!pull_started_ && (dx < -32 || dx > 32 || dy < -10)) pull_ok_ = false;
    if (pull_ok_ && dy >= PULL_PX && dy > (dx < 0 ? -dx : dx)) pull_started_ = true;
    left_ = -dx;
    if (dy > 21 || dy < -21 || dx < -12) right_ok_ = false;
    if (dy > 16 || dy < -16 || dx > 12) swipe_ok_ = false;
    const int limit = interrupted_ ? 9 : DRAG_PX;
    if (dx * dx + dy * dy >= limit * limit) blocked_ = true;
  }
  void scrolled() {
    if (active_) { blocked_ = true; swipe_ok_ = right_ok_ = pull_ok_ = false; }
  }
  void lift(uint32_t now) {
    if (!active_ || lifting_) return;
    lifting_ = true;
    ended_ = now;
  }
  // Called by the LVGL pointer reader, so the decision precedes CLICKED.
  bool pressed(uint32_t now) {
    if (lifting_ && now - ended_ >= RELEASE_MS) {
      active_ = lifting_ = false;
      settling_ = blocked_;
      // A short deliberate pull latches. Returning to the origin cancels.
      pull_ = pull_ok_ && pull_started_ && down_ >= 6;
      back_ = right_ok_ && left_ <= -52 && ended_ - started_ >= MIN_PRESS_MS;
      swipe_ = swipe_ok_ && left_ >= 52 && ended_ - started_ >= MIN_PRESS_MS;
      valid_ = !blocked_ && ended_ - started_ >= MIN_PRESS_MS;
    }
    return active_;
  }
  int pointer_x(int raw) const { return active_ && !blocked_ ? x_ : raw; }
  int pointer_y(int raw) const { return active_ && !blocked_ ? y_ : raw; }
  bool from_edge() const { return x_ <= EDGE_PX; }
  int pull_distance() const { return active_ && pull_ok_ && pull_started_ ? down_ : 0; }
  int vertical() const { return down_; }
  bool take_back() {
    bool back = back_;
    back_ = false;
    return back;
  }
  bool active() const { return active_; }
  bool take_pull() {
    bool found = pull_;
    pull_ = false;
    return found;
  }
  bool take_swipe(int &x, int &y) {
    if (!swipe_) return false;
    swipe_ = false;
    x = x_;
    y = y_;
    return true;
  }
  bool take(int left, int top, int right, int bottom) {
    bool accept = valid_ && x_ >= left && x_ <= right && y_ >= top && y_ <= bottom;
    valid_ = false;
    return accept;
  }

 private:
  int x_{}, y_{}, left_{}, down_{};
  bool pull_ok_{}, pull_{}, pull_started_{}, interrupted_{};
  bool swipe_ok_{}, swipe_{}, right_ok_{}, back_{};
  uint32_t started_{}, ended_{};
  bool blocked_{}, active_{}, lifting_{}, settling_{}, valid_{};
};
}  // namespace esphome::meshcore_controller
