#pragma once
#include <array>

#include "calibration_math.h"
#include "esphome/components/api/custom_api_device.h"
#include "esphome/components/lvgl/lvgl_esphome.h"
#include "esphome/components/meshcore_ble_bridge/meshcore_ble_bridge.h"
#include "esphome/components/meshcore_storage/meshcore_storage.h"
#include "esphome/components/number/number.h"
#include "esphome/components/output/float_output.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/switch/switch.h"
#include "esphome/components/text/text.h"
#include "esphome/components/time/real_time_clock.h"
#include "esphome/components/touchscreen/touchscreen.h"
#include "esphome/core/preferences.h"
#include "policy.h"

namespace esphome::meshcore_controller {
using meshcore_storage::Record;
using Archive = meshcore_storage::Storage;
using Bridge = meshcore_ble_bridge::MeshCoreBLEBridge;
using Outputs = std::array<output::FloatOutput *, 4>;
using Inputs = std::array<sensor::Sensor *, 4>;
using Settings = std::array<number::Number *, 9>;
using Toggles = std::array<switch_::Switch *, 10>;
using Str = std::string;
enum Setting { BRIGHT, TIMEOUT_S, LED_LEVEL, NIGHT, MINIMUM, MAXIMUM, START_HOUR, END_HOUR, SPEED };
enum Toggle { SCREEN, AUTO_LIGHT, LED, PERSIST, LINK_ALERT, ERRORS, WAKE_DM, WAKE_MENTION, QUIET, WAKE_CH };
enum Page {
  CHATS,
  CONTACTS,
  MESH,
  STATS,
  SETTINGS,
  THREAD,
  DETAIL,
  PROFILE,
  OPTIONS,
  QUICK,
  COMPOSE,
  NETWORK,
  CARD,
  DISPLAY,
  LIGHTS,
  PHONE,
  CONFIRM,
  ANTENNA,
  PACKETS,
  LOCKED,
  RADIO,
  EDIT_REPLY,
  LOG_STATS,
  LOG_TESTS,
  HARDWARE,
  CALIBRATE
};

class Controller final : public Component, public api::CustomAPIDevice {
 public:
  void touch_sample(int x, int y, int raw_x, int raw_y) {
    touch_down_ = true;
    touch_x_ = x;
    touch_y_ = y;
    raw_x_ = raw_x;
    raw_y_ = raw_y;
  }
  void touch_release();
  void bind_touch(touchscreen::Touchscreen &, int rotation);
  void start_calibration();
  void startup(int index) { page_ = index == 5 ? HARDWARE : Page(index); }
  void patterns(int direct, int channel, int mention, int favorite, int failed) {
    pulses_ = {0, channel, favorite, mention, direct, failed};
  }
  void bind(bool display_ok, Archive &, Bridge &, time::RealTimeClock &, text::Text &, Outputs, Inputs,
            Settings, Toggles);
  void colors(uint32_t dm, uint32_t ch, uint32_t mention, uint32_t fav) {
    colors_ = {0, ch, fav, mention, dm, 0xff1500};
  }
  void reply(const char *s) { replies_.push_back(s); }
  void message(const Str &, const Str &, const Str &, const Str &, int, const Str &, const Str &);
  void contact(const Str &, const Str &, const Str &, const Str &);
  void radio(const Str &, int, int, float, const Str &, const Str &, const Str &);
  void read_all();
  void test_led() { pulse_.start(DIRECT_MSG, millis(), 400); }
  void loop() override;

 private:
  Archive *sd_{};
  Bridge *link_{};
  time::RealTimeClock *clock_{};
  text::Text *custom_{};
  Outputs out_;
  Inputs in_;
  Settings numbers_;
  Toggles toggles_;
  float value(Setting i) const { return numbers_[i]->state; }
  bool on(Toggle i) const { return toggles_[i]->state; }
  bool online() const { return api::global_api_server->is_connected(true); }
  bool fresh_() const {
    return heartbeat_ && millis() - heartbeat_ < 90000 && online() && link_->tcp_connected();
  }
  bool quiet_();
  void update_light_(uint32_t now);
  void receive_(const Record &, bool);
  bool request_(const Str &op, const Str &target = "", const Str &body = "");
  void notice_(const Str &s);
  std::array<uint32_t, 6> colors_{};
  std::array<int, 6> pulses_{};
  Pulse pulse_;
  int touch_x_{-1}, touch_y_{-1}, raw_x_{}, raw_y_{};
  uint32_t test_rgb_{}, test_at_{};
  lv_obj_t *readout_{};
  touchscreen::Touchscreen *touch_{};
  ESPPreferenceObject calibration_pref_;
  TouchCalibration calibration_;
  FirmwareId firmware_id_{};
  void apply_calibration_();
  void finish_calibration_();
  CalibrationSamples calibration_samples_{};
  uint32_t calibration_activity_{};
  int calibration_step_{};
  bool touch_down_{}, calibration_required_{}, calibration_retry_{};

  float level_{};
  uint32_t heartbeat_{}, tick_{}, logged_{}, slow_{}, last_input_{}, notice_at_{}, started_{}, last_op_{};
  bool mounted_{}, asleep_{}, testing_{}, loading_{}, reload_{}, changed_{}, pending_{}, paint_{};
  int battery_{-1}, rssi_{}, offset_{}, filter_{}, count_{}, action_{}, confirm_{}, selected_{};
  float snr_{-100};
  Signal signal_;
  Str test_channel_, node_, info_, status_, draft_, draft_key_, packet_[6];
  std::vector<const char *> replies_;
  Record rows_[4]{}, chat_{}, detail_{};
  Page page_{CHATS}, back_{CHATS};
  lv_obj_t *root_{}, *bar_{}, *list_{}, *editor_{}, *counter_{}, *shield_{};
  void go_(Page page, int offset = 0);
  void refresh_();
  void draw_();
  void header_();
  void handle_(int action);
  void compose_();
  void update_count_();
  void send_(const Str &body);
  void button_(lv_obj_t *, int, int, int, int, const Str &, int, uint32_t = 0x192D30);
  void row_(const Str &, int = 0, uint32_t = 0x192D30);
  int y_{};
};
}  // namespace esphome::meshcore_controller
