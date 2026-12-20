#pragma once

#ifdef USE_ESP32

#include "mhi.h"

#include "esphome/components/climate/climate.h"
#include "esphome/core/component.h"
#include "esphome/core/helpers.h"

namespace esphome::mhi {

class MhiClimate final : public climate::Climate, public Component, public Parented<MhiComponent> {
 public:
  void setup() override;
  void dump_config() override;
  climate::ClimateTraits traits() override;
  void control(const climate::ClimateCall &call) override;

 protected:
  void apply_state_();
};

}  // namespace esphome::mhi

#endif  // USE_ESP32
