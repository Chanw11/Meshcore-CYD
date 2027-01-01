#pragma once
#include <array>

#include "calibration_math.h"
#include "tap_guard.h"
#include "navigation.h"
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
#include "esphome/core/preferences.h"
#include "policy.h"

namespace esphome::meshcore_controller {
using meshcore_storage::Record;
using Archive = meshcore_storage::Storage;
using Bridge = meshcore_ble_bridge::MeshCoreBLEBridge;
using Outputs = std::array<output::FloatOutput *, 4>;
using Inputs = std::array<sensor::Sensor *, 4>;
using Settings = std::array<number::Number *, 9>;
using Toggles = std::array<switch_::Switch *, 12>;
using Str = std::string;
enum Setting { BRIGHT, TIMEOUT_S, LED_LEVEL, NIGHT, MINIMUM, MAXIMUM, START_HOUR, END_HOUR, SPEED };
enum Toggle { SCREEN, AUTO_LIGHT, LED, PERSIST, LINK_ALERT, ERRORS, WAKE_DM, WAKE_MENTION, QUIET, WAKE_CH, DARK_MODE, INVERT_PANEL };
class Controller final : public Component, public api::CustomAPIDevice {
 public:
  void touch_sample(int raw_x, int raw_y) {
    touch_down_ = true;
    const auto point = calibration_.to_screen(raw_x, raw_y);
    touch_x_ = point[0];
    touch_y_ = point[1];
    if (list_ || tap_.active()) tap_.sample(touch_x_, touch_y_, millis());
    raw_x_ = raw_x;
    raw_y_ = raw_y;
  }
  void touch_release();
  void bind_touch(lv_indev_t *, int rotation);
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
  void message(const Str &, const Str &, const Str &, const Str &, int, const Str &, const Str &, bool wire = false);
  void contact(const Str &, const Str &, const Str &, const Str &);
  void radio(const Str &, int, int, float, const Str &, const Str &, const Str &, bool wire = false);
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
  bool receiving_() const { return link_->ble_ready() && (link_->tcp_connected() || link_->local_ready()); }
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
  lv_indev_t *touch_input_{};
  ESPPreferenceObject calibration_pref_;
  TapGuard tap_;
  int revealed_{-1};
  void swipe_(int x, int y);
  uint32_t light_at_{}, progress_at_{}, wait_at_{}, channel_mask_{UINT32_MAX};
  Str waiting_;
  lv_obj_t *indicator_{};
  lv_obj_t *controls_{}, *control_title_{}, *captions_[6]{};
  uint32_t opened_at_{}, controls_at_{}, power_at_[2]{};
  bool power_started_[2]{}, power_target_[2]{}, dragging_panel_{}, closing_panel_{};
  int panel_from_{}, panel_y_{}, drag_base_{};
  void panel_gesture_(uint32_t now);
  void update_power_(uint32_t now);
  void back_page_();
  lv_obj_t *back_hint_{};
  uint32_t hint_at_{}, list_at_{};
  Navigation history_;
  bool going_back_{};
  int restore_scroll_{-1}, row_height_{};
  uint32_t load_at_{};
  ESPPreferenceObject font_pref_;
  uint8_t font_size_{1};
  lv_obj_t *badges_[2]{}, *battery_label_{};
  void update_badges_();
  unsigned scan_count_{}, profile_index_{};
  bool scan_running_{};
  void open_controls_();
  void close_controls_();
  void update_controls_(uint32_t now);
  void control_action_(int a);
  uint64_t pair_mac_{};
  uint32_t pair_pin_{}, pair_ip_{};
  bool saving_profile_{};
  void finish_profile_(bool ok);
  void footer_(lv_obj_t *parent);
  lv_obj_t *icons_{}, *feedback_{};
  int icon_state_{-1};
  bool pin_changed_{};
  bool pairing_editor_() const { return page_ == IP_EDIT || page_ == MAC_EDIT || page_ == PIN_EDIT; }
  TouchCalibration calibration_;
  bool show_guide_{true};
  void finish_calibration_();
  CalibrationSamples calibration_samples_{};
  uint32_t calibration_activity_{};
  int calibration_step_{};
  bool touch_down_{}, calibration_required_{}, calibration_retry_{};

  float level_{};
  uint32_t heartbeat_{}, tick_{}, logged_{}, slow_{}, last_input_{}, notice_at_{}, started_{}, last_op_{};
  bool mounted_{}, asleep_{}, testing_{}, loading_{}, reload_{}, changed_{}, pending_{}, paint_{};
  int battery_{-1}, rssi_{}, offset_{}, filter_{}, count_{}, action_{}, confirm_{};
  float snr_{-100};
  Signal signal_;
  MirrorWindow mirrors_;
  Activity activity_;
  bool drawn_dark_{true};
  Page drawn_tab_{CHATS};
  uint32_t fixed_children_{};
  bool channel_search_{};
  Str channel_query_, join_name_;
  bool joining_{};
  lv_obj_t *preview_{};
  uint32_t preview_at_{};
  Record incoming_{};
  void show_preview_(const Record &r);
  void close_preview_();
  void conversation_row_(const Record &r, int action);
  int width_() const { return screen_width(calibration_.rotation); }
  int height_() const { return screen_height(calibration_.rotation); }
  Str query_, rename_, prior_name_;
  Page search_from_{CHATS}, detail_from_{THREAD};
  int power_choice_{}, previous_power_{-128};
  void on_wire_(const meshcore_ble_bridge::RadioEvent &event);
  void chart_(const int *values, int count, int low, int high, uint32_t color);
  Str test_channel_, node_, info_, status_, draft_, draft_key_, packet_[6];
  std::vector<const char *> replies_;
  Record rows_[4]{}, sending_{}, chat_{}, detail_{};
  Page page_{CHATS};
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
  void message_bubble_(const Record &record, int action);
  void row_(const Str &, int = 0, uint32_t = 0x192D30);
  int y_{};
};
}  // namespace esphome::meshcore_controller
