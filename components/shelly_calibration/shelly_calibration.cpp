#include "shelly_calibration.h"
#include <cmath>
#include <nvs.h>
#include "esphome/core/log.h"

namespace esphome::shelly_calibration {

static const char *const TAG = "shelly_calibration";
// Shelly scale -> ESPHome reference. Not documented by Shelly: fitted on
// measurements by the free-shelly-ota project.
static constexpr double FACTOR = 1e11;

void ShellyCalibration::setup() {
  double scale[4];  // voltage, current, active power, active energy
  size_t len = sizeof(scale);
  nvs_handle_t handle;
  if (nvs_open("shelly_calib", NVS_READONLY, &handle) != ESP_OK)
    return;
  bool ok = nvs_get_blob(handle, "scales0", scale, &len) == ESP_OK && len == sizeof(scale);
  nvs_close(handle);
  for (int i = 0; ok && i < 3; i++)
    ok = std::isfinite(scale[i]) && scale[i] > 0;
  if (!ok) {
    ESP_LOGW(TAG, "Stored calibration is not valid");
    return;
  }
  this->voltage_ = FACTOR / scale[0];
  this->current_ = FACTOR / scale[1];
  this->power_ = FACTOR / scale[2];
  this->meter_->set_voltage_reference(this->voltage_);
  this->meter_->set_current_reference(this->current_);
  this->meter_->set_power_reference(this->power_);
  this->found_ = true;
}

void ShellyCalibration::dump_config() {
  ESP_LOGCONFIG(TAG, "Shelly calibration:");
  if (!this->found_) {
    ESP_LOGCONFIG(TAG, "  None stored, using the configured references");
    return;
  }
  ESP_LOGCONFIG(TAG,
                "  voltage_reference: %.3f\n"
                "  current_reference: %.3f\n"
                "  power_reference: %.5f",
                this->voltage_, this->current_, this->power_);
}

}  // namespace esphome::shelly_calibration
