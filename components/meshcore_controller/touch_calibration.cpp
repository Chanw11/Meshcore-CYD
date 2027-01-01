#include "esp_app_desc.h"
#include "meshcore_controller.h"

namespace esphome::meshcore_controller {

void Controller::bind_touch(lv_indev_t *input, int rotation) {
  if (!input || !root_) return;
  touch_input_ = input;
  // Calibration is in panel coordinates. Feed LVGL the final point directly:
  // the stock ESPHome listener rotates its coordinates from the native display frame.
  lv_indev_set_scroll_limit(input, TapGuard::DRAG_PX);
  lv_indev_set_driver_data(input, this);
  lv_indev_set_read_cb(input, [](lv_indev_t *device, lv_indev_data_t *data) {
    auto *self = static_cast<Controller *>(lv_indev_get_driver_data(device));
    if (self->tap_.active()) self->touch_down_ = self->tap_.pressed(millis());
    data->state = self->touch_down_ ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    if (self->touch_down_) {
      data->point.x = self->touch_x_;
      data->point.y = self->touch_y_;
    }
  });
  calibration_.rotation = rotation;
  const auto *app = esp_app_get_description();
  std::copy_n(app->app_elf_sha256, firmware_id_.size(), firmware_id_.begin());
  calibration_pref_ = global_preferences->make_preference<SavedCalibration>(0x0610e4a7);
  SavedCalibration saved;
  if (calibration_pref_.load(&saved) && saved.touch.valid(rotation)) {
    calibration_ = saved.touch;
    if (saved.matches(firmware_id_, rotation)) return;
  }
  calibration_required_ = true;
  start_calibration();
}

void Controller::start_calibration() {
  if (!touch_input_ || !root_ || page_ == CALIBRATE) return;
  toggles_[SCREEN]->turn_on();
  calibration_step_ = 0;
  calibration_retry_ = false;
  calibration_activity_ = millis();
  go_(CALIBRATE);
}

void Controller::touch_release() {
  if (tap_.active()) {
    tap_.lift(millis());
    return;
  }
  const bool captured = touch_down_;
  touch_down_ = false;
  if (!captured || page_ != CALIBRATE || paint_) return;
  calibration_samples_[calibration_step_++] = {raw_x_, raw_y_};
  calibration_activity_ = millis();
  if (calibration_step_ == 4)
    finish_calibration_();
  else
    paint_ = true;
}

void Controller::finish_calibration_() {
  TouchCalibration next;
  const bool plausible = fit_calibration(calibration_samples_, calibration_.rotation, next);
  if (!plausible && calibration_required_) {
    calibration_step_ = 0;
    calibration_retry_ = true;
    paint_ = true;
    return;
  }

  const bool first_boot = calibration_required_;
  const char *result = "Calibration rejected. Try again.";
  if (plausible) {
    calibration_ = next;
    const SavedCalibration record{calibration_, firmware_id_};
    bool saved = calibration_pref_.save(&record) && global_preferences->sync();
    calibration_required_ = false;
    result = saved ? "Touch calibration saved" : "Calibration applied for this session";
  }
  go_(first_boot && plausible ? TIPS : HARDWARE);
  notice_(result);
}

}  // namespace esphome::meshcore_controller
