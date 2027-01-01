#include "../components/meshcore_controller/calibration_math.h"
#include "../components/meshcore_controller/policy.h"
#include "../components/meshcore_controller/tap_guard.h"
#include <cassert>
#include "../components/meshcore_controller/navigation.h"
#include "../components/meshcore_controller/display_text.h"
using namespace esphome::meshcore_controller;

static void test_menu_gestures() {
  TapGuard guard;
  auto click = [&]() { return guard.take(10, 20, 180, 62); };
  auto release = [&](uint32_t at) {
    guard.lift(at);
    assert(guard.pressed(at + 59));
    assert(!guard.pressed(at + 60));
  };

  guard.sample(80, 10, 100);
  guard.sample(90, 92, 180);
  assert(guard.pull_distance() == 82);
  release(210);
  assert(guard.take_pull() && !guard.take_pull() && !click());
  guard.sample(120, 6, 380);
  guard.sample(123, 23, 402);
  guard.sample(125, 19, 423);
  release(430);
  assert(guard.take_pull() && !click());
  guard = {};
  guard.sample(120, 6, 100);
  guard.sample(120, 28, 160);
  guard.sample(120, 7, 220);
  release(250);
  assert(!guard.take_pull() && !click());
  guard = {};
  TapGuard right;
  right.sample(20, 80, 0);
  right.sample(103, 83, 85);
  right.lift(100);
  assert(!right.pressed(170) && right.take_back() && !right.take_back());
  assert(right.from_edge() && !right.take(0, 0, 239, 319));
  right.sample(20, 80, 500);
  right.sample(90, 115, 600);
  right.lift(630);
  assert(!right.pressed(720) && !right.take_back());
  guard.sample(80, 35, 500);
  guard.sample(80, 115, 580);
  release(630);
  assert(!guard.take_pull());
  guard.sample(80, 10, 900);
  guard.sample(140, 90, 950);
  release(990);
  assert(!guard.take_pull());
  guard.sample(90, 12, 1300);
  release(1380);
  assert(!guard.take_pull() && guard.take(0, 0, 239, 28));
  guard = {};

  // Small resistive jitter is a valid tap, once, on the original target.
  guard.sample(45, 32, 0);
  guard.sample(49, 29, 50);
  release(75);
  assert(click() && !click());
  guard.sample(45, 32, 200);
  release(220);
  assert(click());  // Quick stylus tap.
  guard.sample(45, 32, 285);
  release(293);
  assert(!click());

  // Drag out and back. A lift bounce on a new row must also be suppressed.
  guard.sample(45, 32, 300);
  guard.sample(45, 85, 340);
  guard.sample(45, 33, 385);
  release(420);
  assert(!click());
  guard.sample(45, 32, 510);
  release(570);
  assert(!click());

  // A deliberate tap just after scroll settling must register.
  guard.sample(45, 32, 700);
  release(755);
  assert(click());

  // Pressure drops for 40 ms during a swipe. Treat it as one gesture.
  guard.sample(45, 32, 850);
  guard.lift(900);
  assert(guard.pressed(930));
  guard.sample(45, 41, 940);
  release(990);
  assert(!click());
  guard.sample(45, 32, 1300);
  guard.scrolled();
  release(1400);
  assert(!click());

  // A short sideways slip between buttons cannot activate either by retargeting.
  guard.sample(9, 32, 1700);
  guard.sample(12, 32, 1740);
  release(1790);
  assert(!click());
  guard.sample(45, 32, 2000);
  guard.sample(55, 32, 2060);
  assert(guard.pointer_x(55) == 45 && guard.pointer_y(34) == 32);
  release(2100);
  assert(click());  // Finger wobble inside the original button.
  guard.sample(45, 32, 2200);
  guard.sample(45, 46, 2220);
  assert(guard.pointer_y(46) == 46);
  release(2240);
  assert(!click());
  guard = {};

  int x, y;
  guard.sample(160, 34, 2310);
  guard.sample(75, 40, 2370);
  release(2410);
  assert(!click() && guard.take_swipe(x, y) && x == 160 && y == 34);
  assert(!guard.take_swipe(x, y));
  guard.sample(160, 34, 2760);
  guard.sample(75, 68, 2810);
  guard.sample(74, 34, 2840);
  release(2870);
  assert(!guard.take_swipe(x, y) && !click());
  guard.sample(160, 34, 3100);
  guard.sample(75, 34, 3160);
  guard.scrolled();
  release(3200);
  assert(!guard.take_swipe(x, y) && !click());

  // A deliberate tap works after settling, including millis() rollover.
  guard.sample(45, 32, 3500);
  release(3560);
  assert(click());
  guard.sample(45, 32, 0xffffffc0u);
  release(0xfffffff8u);
  assert(click());
}

int main() {
  Navigation nav;
  nav.visit({CHATS, 4, 1, 70}, NETWORK);
  auto last = nav.back();
  assert(last.page == CHATS && last.filter == 1 && last.offset == 4 && last.scroll == 70);
  nav.visit({CHANNELS, 0, 0, 12}, THREAD);
  nav.visit({THREAD, 0, 0, 70}, SETTINGS);
  nav.visit({SETTINGS, 0, 0, 37}, NETWORK);
  assert(nav.back().page == SETTINGS);
  nav.changed_chat();
  assert(nav.back().page == CHANNELS);
  nav.visit({COMPANION, 0, 0, 0}, CONFIRM);
  nav.visit({CONFIRM, 0, 0, 0}, DISCOVER);
  assert(nav.back().page == COMPANION);
  for (int i = 0; i < 20; ++i) nav.visit({SETTINGS, i, 0, 0}, RADIO);
  for (int i = 19; i >= 8; --i) assert(nav.back().offset == i);
  assert(nav.back().page == CHATS);
  assert(preview_allowed(false, false, false));
  assert(!preview_allowed(true, false, false) && !preview_allowed(false, true, false));
  assert(!preview_allowed(false, false, true));
  assert(wake_message(false, true, false, false));
  assert(wake_message(false, false, true, true));
  assert(!wake_message(true, true, true, true) && !wake_message(false, false, false, true));
  assert(display_text("Hi \U0001f44d\U0001f3fd") == "Hi \ue005");
  assert(display_text("caf\u00e9\u2026 \u2764\ufe0f") == "cafe... \ue004");
  assert(display_text("\uf00c Sent \U0001f984") == "\uf00c Sent [emoji]");
  assert(display_text("\xf0\x9f") == "?");
  assert(std::string(delivery("queued")) == "Queued for radio...");
  test_menu_gestures();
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
  assert(!strcmp(delivery("unconfirmed"), "Sent / No ACK"));
  assert(!strcmp(delivery("accepted"), "Sent"));
  assert(!strcmp(delivery("repeated"), "Sent / Repeated"));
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
  SavedCalibration saved;
  saved.touch.rotation = 90;
  assert(saved.matches(90));
  saved.reserved[31] = 2;
  assert(saved.matches(90) && !saved.matches(270));
  saved.touch.x_max = 100;
  assert(!saved.matches(90));
  Signal s;
  for(int i=0;i<30;i++) s.add(-110+i);
  assert(s.low==-110 && s.high==-81 && s.count==30 && s.samples[5]==-81);
}
