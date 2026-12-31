#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>

namespace esphome::meshcore_controller {
inline constexpr int CAL_X0 = 24, CAL_Y0 = 44;
inline int screen_width(int angle) { return angle % 180 ? 320 : 240; }
inline int screen_height(int angle) { return angle % 180 ? 240 : 320; }
using CalibrationSamples = std::array<std::array<int, 2>, 4>;

struct TouchCalibration {
  int16_t x_min{250}, x_max{3850}, y_min{250}, y_max{3850};
  uint16_t rotation{};
  uint8_t swap{1}, mirror_x{1}, mirror_y{};
  bool valid(int angle) const;
  std::array<int, 2> to_screen(int raw_x, int raw_y) const {
    if (swap) std::swap(raw_x, raw_y);
    auto map_axis = [](int raw, int low, int high, int pixels, bool mirror) {
      const int range = high - low;
      const int offset = std::clamp(raw - low, 0, range);
      const int position = mirror ? range - offset : offset;
      return (position * (pixels - 1) + range / 2) / range;
    };
    return {map_axis(raw_x, x_min, x_max, screen_width(rotation), mirror_x),
            map_axis(raw_y, y_min, y_max, screen_height(rotation), mirror_y)};
  }
};

inline bool TouchCalibration::valid(int angle) const {
  return rotation == angle && x_min >= 0 && y_min >= 0 && x_max <= 4095 && y_max <= 4095 &&
         x_max - x_min >= 1200 && y_max - y_min >= 1200 && swap <= 1 && mirror_x <= 1 && mirror_y <= 1;
}

using FirmwareId = std::array<uint8_t, 32>;

struct SavedCalibration {
  TouchCalibration touch;
  FirmwareId firmware{};
  bool matches(const FirmwareId &running, int rotation) const {
    return touch.valid(rotation) && firmware == running;
  }
};

// Samples are in screen order: top-left, top-right, bottom-left, bottom-right.
inline bool fit_calibration(const CalibrationSamples &p, int rotation, TouchCalibration &out) {
  int dx[2], dy[2];
  for (int i = 0; i < 2; ++i) {
    dx[i] = (p[1][i] + p[3][i] - p[0][i] - p[2][i]) / 2;
    dy[i] = (p[2][i] + p[3][i] - p[0][i] - p[1][i]) / 2;
  }
  const int x = std::abs(dx[1]) > std::abs(dx[0]) ? 1 : 0;
  const int y = 1 - x;
  TouchCalibration next;
  next.rotation = rotation;
  next.swap = x;
  next.mirror_x = dx[x] < 0;
  next.mirror_y = dy[y] < 0;
  auto bounds = [](int at_start, int delta, int pixel_start, int pixel_end, int span) {
    int first = at_start - delta * pixel_start / (pixel_end - pixel_start);
    int last = first + delta * span / (pixel_end - pixel_start);
    return std::array{std::clamp(std::min(first, last), 0, 4095), std::clamp(std::max(first, last), 0, 4095)};
  };
  auto x_bounds = bounds((p[0][x] + p[2][x]) / 2, dx[x], CAL_X0, screen_width(rotation) - 25, screen_width(rotation) - 1);
  auto y_bounds = bounds((p[0][y] + p[1][y]) / 2, dy[y], CAL_Y0, screen_height(rotation) - 27, screen_height(rotation) - 1);
  next.x_min = x_bounds[0];
  next.x_max = x_bounds[1];
  next.y_min = y_bounds[0];
  next.y_max = y_bounds[1];

  const bool plausible = next.valid(rotation) && std::abs(dx[x]) >= 950 && std::abs(dy[y]) >= 950 &&
                         std::abs(dx[y]) < std::abs(dy[y]) / 4 && std::abs(dy[x]) < std::abs(dx[x]) / 4 &&
                         std::abs(p[0][x] - p[2][x]) < 500 && std::abs(p[1][x] - p[3][x]) < 500 &&
                         std::abs(p[0][y] - p[1][y]) < 500 && std::abs(p[2][y] - p[3][y]) < 500;
  if (plausible) out = next;
  return plausible;
}
}  // namespace esphome::meshcore_controller
