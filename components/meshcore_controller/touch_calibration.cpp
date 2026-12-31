#include "esp_app_desc.h"
#include "meshcore_controller.h"

namespace esphome::meshcore_controller {

void Controller::bind_touch(touchscreen::Touchscreen &touch, int rotation) {
  touch_ = &touch;
  calibration_.rotation = rotation;
  const auto *app = esp_app_get_description();
  std::copy_n(app->app_elf_sha256, firmware_id_.size(), firmware_id_.begin());
  calibration_pref_ = global_preferences->make_preference<SavedCalibration>(0x01e8bf52);
  SavedCalibration saved;
  if (calibration_pref_.load(&saved) && saved.touch.valid(rotation)) {
    calibration_ = saved.touch;
    apply_calibration_();
    if (saved.matches(firmware_id_, rotation)) return;
  }
  calibration_required_ = true;
  start_calibration();
}

void Controller::apply_calibration_() {
  touch_->set_swap_xy(calibration_.swap);
  touch_->set_mirror_x(calibration_.mirror_x);
  touch_->set_mirror_y(calibration_.mirror_y);
  touch_->set_calibration(calibration_.x_min, calibration_.x_max, calibration_.y_min, calibration_.y_max);
}

void Controller::start_calibration() {
  if (!touch_ || !root_ || page_ == CALIBRATE) return;
  toggles_[SCREEN]->turn_on();
  touch_->set_swap_xy(false);
  calibration_step_ = 0;
  calibration_retry_ = false;
  calibration_activity_ = millis();
  go_(CALIBRATE);
}

void Controller::touch_release() {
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

  const char *result = "Calibration rejected. Try again.";
  if (plausible) {
    calibration_ = next;
    const SavedCalibration record{calibration_, firmware_id_};
    bool saved = calibration_pref_.save(&record) && global_preferences->sync();
    calibration_required_ = false;
    result = saved ? "Touch calibration saved" : "Calibration applied for this session";
  }
  apply_calibration_();
  go_(HARDWARE);
  notice_(result);
}

}  // namespace esphome::meshcore_controller
