#pragma once

#ifdef USE_ESP32

#include "bus.h"

#include "esphome/core/component.h"
#include "esphome/core/defines.h"
#include "esphome/core/helpers.h"
#ifdef USE_SENSOR
#include "esphome/components/sensor/sensor.h"
#endif
#ifdef USE_BINARY_SENSOR
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif
#ifdef USE_SWITCH
#include "esphome/components/switch/switch.h"
#endif
#ifdef USE_SELECT
#include "esphome/components/select/select.h"
#endif

#include <array>
#include <cmath>
#include <cstdint>

namespace esphome::mhi {

// Mode codes in DB0 bits 4:2.
enum Mode : uint8_t { MODE_AUTO = 0, MODE_DRY = 1, MODE_COOL = 2, MODE_FAN = 3, MODE_HEAT = 4 };

// Fan codes in DB1 bits 2:0, named as the remote names them.
enum Fan : uint8_t { FAN_ULTRA_LOW = 0, FAN_LOW = 1, FAN_MEDIUM = 2, FAN_HIGH = 6, FAN_AUTO = 7 };

// Up/down vanes: positions 0-3 in DB1 bits 5:4, then swing (DB0 bit 6). The vertical_vanes select's options are in
// this order.
enum VerticalVanes : uint8_t {
  VERTICAL_UP = 0,
  VERTICAL_UP_CENTER = 1,
  VERTICAL_CENTER_DOWN = 2,
  VERTICAL_DOWN = 3,
  VERTICAL_SWING = 4,
};

// Left/right vanes: positions 0-6 in DB16 bits 2:0, then swing (DB17 bit 0). The horizontal_vanes select's options
// are in this order.
enum HorizontalVanes : uint8_t {
  HORIZONTAL_LEFT = 0,
  HORIZONTAL_LEFT_CENTER = 1,
  HORIZONTAL_CENTER = 2,
  HORIZONTAL_CENTER_RIGHT = 3,
  HORIZONTAL_RIGHT = 4,
  HORIZONTAL_WIDE = 5,
  HORIZONTAL_SPOT = 6,
  HORIZONTAL_SWING = 7,
};

/// What the AC reports in every frame.
struct State {
  bool power{false};
  uint8_t mode{MODE_AUTO};
  uint8_t fan{FAN_AUTO};
  float target_temperature{NAN};
  float room_temperature{NAN};
  uint8_t vertical_vanes{VERTICAL_SWING};
  uint8_t horizontal_vanes{HORIZONTAL_SWING};
  bool three_d_auto{false};
  bool hot_start{false};
  bool compressor{false};
  bool compressor_demand{false};
  bool defrost{false};
  bool heating{false};

  bool operator==(const State &other) const;
};

/// Operation data: values the AC sends only when asked, in the order they are asked.
enum Item : uint8_t {
  ITEM_INTERNAL_SETPOINT,
  ITEM_RETURN_AIR,
  ITEM_INDOOR_U_BEND,
  ITEM_INDOOR_GAS_HEADER,
  ITEM_HUMIDITY,
  ITEM_INDOOR_FAN_STEP,
  ITEM_FLAGS,
  ITEM_RUN_ENERGY,
  ITEM_INDOOR_RUN_HOURS,
  ITEM_OUTDOOR_AIR,
  ITEM_OUTDOOR_COIL,
  ITEM_OUTDOOR_COIL_FINE,
  ITEM_COMPRESSOR_FREQUENCY,
  ITEM_CURRENT,
  ITEM_DISCHARGE_PIPE,
  ITEM_DISCHARGE_SUPERHEAT,
  ITEM_EXPANSION_VALVE,
  ITEM_OUTDOOR_FAN_STEP,
  ITEM_PROTECTION_STATE,
  ITEM_COMPRESSOR_RUN_HOURS,
  ITEM_COUNT,
};

class MhiComponent : public Component {
 public:
  void set_pins(uint8_t mosi, uint8_t miso, uint8_t clk) {
    this->mosi_pin_ = mosi;
    this->miso_pin_ = miso;
    this->clk_pin_ = clk;
  }
  void set_long_frame(bool long_frame) { this->long_frame_ = long_frame; }
#ifdef USE_SENSOR
  void set_external_temperature_sensor(sensor::Sensor *sensor) { this->external_temperature_sensor_ = sensor; }
#endif

  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  const State &state() const { return this->state_; }
  bool has_state() const { return this->has_state_; }
  template<typename F> void add_on_state_callback(F &&callback) {
    this->state_callback_.add(std::forward<F>(callback));
  }

  // Controls. Each takes effect when the AC echoes it in a frame, a few tens of ms later.
  void set_power(bool on);
  void set_mode(Mode mode);
  void set_target_temperature(float temperature);
  void set_fan(Fan fan);
  void set_vertical_vanes(size_t index);
  void set_horizontal_vanes(size_t index);
  void set_three_d_auto(bool on);
  /// Writes operation data item 0x21; the AC keeps it across power-off.
  void set_silent_mode(bool on);
  /// NAN hands regulation back to the AC's own sensor.
  void set_external_temperature(float temperature);
  void set_active_mode(bool active);

#ifdef USE_SENSOR
  SUB_SENSOR(frame_errors)
  SUB_SENSOR(internal_setpoint)
  SUB_SENSOR(return_air_temperature)
  SUB_SENSOR(indoor_u_bend_temperature)
  SUB_SENSOR(indoor_gas_header_temperature)
  SUB_SENSOR(humidity)
  SUB_SENSOR(indoor_fan_step)
  SUB_SENSOR(run_energy)
  SUB_SENSOR(indoor_run_hours)
  SUB_SENSOR(outdoor_air_temperature)
  SUB_SENSOR(outdoor_coil_temperature)
  SUB_SENSOR(outdoor_coil_fine_temperature)
  SUB_SENSOR(compressor_frequency)
  SUB_SENSOR(current)
  SUB_SENSOR(power)
  SUB_SENSOR(energy)
  SUB_SENSOR(discharge_pipe_temperature)
  SUB_SENSOR(discharge_superheat)
  SUB_SENSOR(expansion_valve)
  SUB_SENSOR(outdoor_fan_step)
  SUB_SENSOR(protection_state)
  SUB_SENSOR(compressor_run_hours)
#endif
#ifdef USE_BINARY_SENSOR
  SUB_BINARY_SENSOR(hot_start)
  SUB_BINARY_SENSOR(compressor)
  SUB_BINARY_SENSOR(compressor_demand)
  SUB_BINARY_SENSOR(defrost)
  SUB_BINARY_SENSOR(heating)
#endif
#ifdef USE_SWITCH
  SUB_SWITCH(silent_mode)
  SUB_SWITCH(three_d_auto)
  SUB_SWITCH(active_mode)
#endif
#ifdef USE_SELECT
  SUB_SELECT(vertical_vanes)
  SUB_SELECT(horizontal_vanes)
#endif

 protected:
  void handle_frame_(const Received &received);
  void handle_answer_(uint8_t number, bool indoor, uint8_t db10, uint8_t db11, uint8_t db12);
  void handle_item_(Item item, uint8_t db10, uint8_t db11, uint8_t db12);
  static float decode_(Item item, uint8_t db10, uint8_t db11, uint8_t db12);
#ifdef USE_SENSOR
  sensor::Sensor *sensor_(Item item) const;
#endif
  void request_next_();
  void expire_items_();
  void publish_state_(const State &old, bool first);
  void update_energy_(float current);
  /// Hands the edited frame to the bus.
  void commit_();
  void clear_writes_();
  bool item_wanted_(Item item) const;

  Bus bus_;
  uint8_t mosi_pin_{0};
  uint8_t miso_pin_{0};
  uint8_t clk_pin_{0};
  bool long_frame_{true};
  bool active_{true};
#ifdef USE_SENSOR
  sensor::Sensor *external_temperature_sensor_{nullptr};
#endif

  /// The frame the board sends; set-bits and requests are cleared once the AC has received it.
  Frame frame_{};
  uint32_t sequence_{1};

  State state_{};
  bool has_state_{false};
  uint8_t last_db3_{0};
  CallbackManager<void()> state_callback_;

  uint32_t wanted_{0};
  uint8_t next_item_{0};
  /// The item asked for; ITEM_COUNT when none.
  uint8_t pending_item_{ITEM_COUNT};
  uint32_t pending_since_{0};
  bool current_turn_{false};
  uint32_t answered_at_[ITEM_COUNT]{};
  std::array<uint8_t, 5> last_answer_{};
  // Not a count, so the first loop publishes 0.
  uint32_t last_frame_errors_{UINT32_MAX};
  uint32_t last_frame_at_{0};

  float energy_{0.0f};
  float power_{NAN};
  uint32_t power_at_{0};
};

}  // namespace esphome::mhi

#endif  // USE_ESP32
