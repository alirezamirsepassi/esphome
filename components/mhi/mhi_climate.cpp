#ifdef USE_ESP32

#include "mhi_climate.h"

#include "esphome/core/log.h"

#include <array>
#include <utility>

namespace esphome::mhi {

ESPHOME_LOG_TAG(TAG, "mhi.climate");

static constexpr std::array MODES{
    std::pair{MODE_AUTO, climate::CLIMATE_MODE_HEAT_COOL}, std::pair{MODE_DRY, climate::CLIMATE_MODE_DRY},
    std::pair{MODE_COOL, climate::CLIMATE_MODE_COOL},      std::pair{MODE_FAN, climate::CLIMATE_MODE_FAN_ONLY},
    std::pair{MODE_HEAT, climate::CLIMATE_MODE_HEAT},
};

// The remote's Ultra Low is ESPHome's Quiet.
static constexpr std::array FANS{
    std::pair{FAN_ULTRA_LOW, climate::CLIMATE_FAN_QUIET}, std::pair{FAN_LOW, climate::CLIMATE_FAN_LOW},
    std::pair{FAN_MEDIUM, climate::CLIMATE_FAN_MEDIUM},   std::pair{FAN_HIGH, climate::CLIMATE_FAN_HIGH},
    std::pair{FAN_AUTO, climate::CLIMATE_FAN_AUTO},
};

void MhiClimate::setup() {
  this->parent_->add_on_state_callback([this]() { this->apply_state_(); });
  if (this->parent_->has_state())
    this->apply_state_();
}

void MhiClimate::dump_config() { LOG_CLIMATE("", "MHI Climate", this); }

climate::ClimateTraits MhiClimate::traits() {
  climate::ClimateTraits traits;
  traits.add_feature_flags(climate::CLIMATE_SUPPORTS_CURRENT_TEMPERATURE | climate::CLIMATE_SUPPORTS_ACTION);
  traits.add_supported_mode(climate::CLIMATE_MODE_OFF);
  for (const auto &[code, mode] : MODES)
    traits.add_supported_mode(mode);
  for (const auto &[code, fan] : FANS)
    traits.add_supported_fan_mode(fan);
  // The unit takes half degrees but acts on whole ones (absalom-muc/MHI-AC-Ctrl#81).
  traits.set_visual_min_temperature(18.0f);
  traits.set_visual_max_temperature(30.0f);
  traits.set_visual_temperature_step(1.0f);
  traits.set_visual_current_temperature_step(0.1f);
  return traits;
}

void MhiClimate::control(const climate::ClimateCall &call) {
  MhiComponent *hub = this->parent_;
  if (const auto temperature = call.get_target_temperature())
    hub->set_target_temperature(*temperature);
  if (const auto mode = call.get_mode()) {
    if (*mode == climate::CLIMATE_MODE_OFF) {
      hub->set_power(false);
    } else {
      for (const auto &[code, climate_mode] : MODES) {
        if (climate_mode == *mode) {
          hub->set_power(true);
          hub->set_mode(code);
        }
      }
    }
  }
  if (const auto fan_mode = call.get_fan_mode()) {
    for (const auto &[code, fan] : FANS) {
      if (fan == *fan_mode)
        hub->set_fan(code);
    }
  }
  // The state is published when the AC echoes the change.
}

void MhiClimate::apply_state_() {
  const State &s = this->parent_->state();
  this->target_temperature = s.target_temperature;
  this->current_temperature = s.room_temperature;

  climate::ClimateMode mode = climate::CLIMATE_MODE_OFF;
  for (const auto &[code, climate_mode] : MODES) {
    if (code == s.mode)
      mode = climate_mode;
  }
  for (const auto &[code, fan] : FANS) {
    if (code == s.fan)
      this->fan_mode = fan;
  }

  if (!s.power) {
    this->mode = climate::CLIMATE_MODE_OFF;
    this->action = climate::CLIMATE_ACTION_OFF;
  } else {
    this->mode = mode;
    if (mode == climate::CLIMATE_MODE_FAN_ONLY) {
      this->action = climate::CLIMATE_ACTION_FAN;
    } else if (!s.compressor) {
      this->action = climate::CLIMATE_ACTION_IDLE;
    } else if (mode == climate::CLIMATE_MODE_DRY) {
      this->action = climate::CLIMATE_ACTION_DRYING;
    } else if (mode == climate::CLIMATE_MODE_HEAT || (mode == climate::CLIMATE_MODE_HEAT_COOL && s.heating)) {
      this->action = climate::CLIMATE_ACTION_HEATING;
    } else {
      this->action = climate::CLIMATE_ACTION_COOLING;
    }
  }
  this->publish_state();
}

}  // namespace esphome::mhi

#endif  // USE_ESP32
