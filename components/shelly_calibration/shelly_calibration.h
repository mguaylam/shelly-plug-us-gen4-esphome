#pragma once
#include "esphome/components/bl0942/bl0942.h"
#include "esphome/core/component.h"

namespace esphome::shelly_calibration {

// Reads the scales written by the conversion firmware (nvs namespace
// "shelly_calib", blob "scales0") and sets the BL0942 references from them.
// They replace references given in the YAML. Without them, nothing changes.
class ShellyCalibration final : public Component {
 public:
  explicit ShellyCalibration(bl0942::BL0942 *meter) : meter_(meter) {}
  void setup() override;
  void dump_config() override;
  // Before the BL0942 setup, which derives the energy reference.
  float get_setup_priority() const override { return setup_priority::HARDWARE; }

 protected:
  bl0942::BL0942 *meter_;
  float voltage_{0}, current_{0}, power_{0};
  bool found_{false};
};

}  // namespace esphome::shelly_calibration
