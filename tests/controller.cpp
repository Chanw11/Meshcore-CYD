#include "../components/meshcore_controller/calibration_math.h"
#include "../components/meshcore_controller/policy.h"
#include <cassert>
using namespace esphome::meshcore_controller;

int main() {
  assert(budget("c0", "A\xc3\xa9") == 155);
  assert(!budget("c0", ""));
  assert(budget(std::string(64,'c'), "") == 160);
  assert(destination("c123456789ab"));
  assert(channel_key("c255"));
  for (auto key : {"c256","c00","../","/contacts","c-1","c","c1x","zzzzzzzzzzzz"})
    assert(!destination(key));
  char preview[3]{};
  copy_text(preview, "A\xc3\xa9");
  assert(std::string(preview) == "A");
  assert(quiet_time(23,22,7) && quiet_time(0,22,7) && !quiet_time(7,22,7));
  assert(quiet_time(8,8,10) && !quiet_time(10,8,10));
  MirrorWindow seen;
  seen.remember(123, 0xfffffff0, true);
  assert(!seen.paired(123, 12, true) && seen.paired(123, 12, false));
  assert(!seen.paired(123, 13, false));
  seen.remember(124, 0, false);
  assert(!seen.paired(124, 16000, true));
  Activity traffic;
  traffic.received(20, true);
  traffic.received(61000, false);
  assert(traffic.minute[10] == 1 && traffic.minute[11] == 1);
  traffic.advance(900000);
  for (int n : traffic.minute) assert(n == 0);
  assert(traffic.direct == 1 && traffic.channels == 1);
  assert(!strcmp(delivery("ack"), "ACK received") && strcmp(delivery("sent"), "ACK received"));
  Pulse p;
  uint32_t now = 0xffffff00;
  p.start(DIRECT_MSG, now, 400);
  p.start(CHANNEL, now+100, 400);
  assert(p.current(now+100)==DIRECT_MSG && p.lit(now+100));
  assert(!p.lit(now+250) && p.lit(now+400) && p.lit(now+800));
  assert(p.current(now+1200)==NONE);
  p.start(FAILURE, now+1201, 400);
  assert(p.current(now+1801)==NONE);
  p.start(STAR, now+2000, 300, 4);
  assert(p.lit(now+2900) && !p.lit(now+3050) && p.current(now+3200)==NONE);
  for (int angle : {0, 90, 180, 270}) {
    int width = screen_width(angle), height = screen_height(angle);
    for (int swap = 0; swap < 2; ++swap) {
      for (int mirror_x = 0; mirror_x < 2; ++mirror_x) {
        for (int mirror_y = 0; mirror_y < 2; ++mirror_y) {
          CalibrationSamples points{};
          for (int i = 0; i < 4; ++i) {
            int x = i & 1 ? width - 25 : CAL_X0;
            int y = i & 2 ? height - 27 : CAL_Y0;
            points[i][swap] = 200 + (mirror_x ? (width - 1) - x : x) * 3600 / (width - 1);
            points[i][1-swap] = 300 + (mirror_y ? (height - 1) - y : y) * 3400 / (height - 1);
          }
          TouchCalibration fitted;
          assert(fit_calibration(points, angle, fitted));
          assert(fitted.swap == swap && fitted.mirror_x == mirror_x && fitted.mirror_y == mirror_y);
          assert(std::abs(fitted.x_min - 200) <= 2 && std::abs(fitted.x_max - 3800) <= 2);
          assert(std::abs(fitted.y_min - 300) <= 2 && std::abs(fitted.y_max - 3700) <= 2);
          // Feed the same final display coordinates used by the LVGL pointer callback.
          for (int i = 0; i < 4; ++i) {
            const auto mapped = fitted.to_screen(points[i][0], points[i][1]);
            assert(std::abs(mapped[0] - (i & 1 ? width - 25 : CAL_X0)) <= 1);
            assert(std::abs(mapped[1] - (i & 2 ? height - 27 : CAL_Y0)) <= 1);
          }
          auto edge = [&](int x, int y) {
            std::array<int, 2> raw{};
            raw[swap] = mirror_x ? 4095 - x : x;
            raw[1-swap] = mirror_y ? 4095 - y : y;
            return fitted.to_screen(raw[0], raw[1]);
          };
          assert((edge(0,4095) == std::array<int, 2>{0, height - 1}));
          assert((edge(4095,4095) == std::array<int, 2>{width - 1, height - 1}));
          assert(!fitted.valid((angle + 90) % 360));
          points[3] = points[0];
          assert(!fit_calibration(points, angle, fitted));
        }
      }
    }
  }
  FirmwareId first{};
  first[0] = 1;
  FirmwareId updated = first;
  updated[31] = 2;
  SavedCalibration saved;
  saved.touch.rotation = 90;
  assert(!saved.matches(first, 90));
  saved.firmware = first;
  assert(saved.matches(first, 90));
  assert(!saved.matches(updated, 90));
  assert(!saved.matches(first, 270));
  saved.touch.x_max = 100;
  assert(!saved.matches(first, 90));
  Signal s;
  for(int i=0;i<30;i++) s.add(-110+i);
  assert(s.low==-110 && s.high==-81 && s.count==30 && s.samples[5]==-81);
}
