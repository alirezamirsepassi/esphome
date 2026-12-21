#ifdef USE_ESP32

#include "mhi.h"
#include "tables.h"

#include "esphome/core/hal.h"
#include "esphome/core/log.h"

#include <algorithm>

namespace esphome::mhi {

ESPHOME_LOG_TAG(TAG, "mhi");

// Request groups (MISO DB6). The AC answers with the item's real group in MOSI DB6 bit 7 (1 = indoor).
static constexpr uint8_t GROUP_ANY = 0x80;  // The group MHI's Wi-Fi module uses; every item answers to it.
static constexpr uint8_t GROUP_OUTDOOR = 0x40;
static constexpr uint8_t GROUP_INDOOR = 0xC0;

struct ItemSpec {
  uint8_t group;
  uint8_t number;
  bool indoor;
};

// In Item order. Group 0x80 wherever the number is unambiguous; the four numbers both units have (1E, 1F, 80, 81)
// are asked in their own group, because group 0x80 returns both units' answers for them.
static constexpr ItemSpec ITEMS[ITEM_COUNT] = {
    {GROUP_ANY, 0x05, true},       // internal setpoint
    {GROUP_INDOOR, 0x80, true},    // return air
    {GROUP_INDOOR, 0x81, true},    // indoor coil, U-bend (THI-R1)
    {GROUP_ANY, 0x87, true},       // indoor coil, gas header (THI-R3)
    {GROUP_ANY, 0xAD, true},       // humidity
    {GROUP_INDOOR, 0x1F, true},    // indoor fan step
    {GROUP_ANY, 0xDD, true},       // flags (silent mode)
    {GROUP_ANY, 0x94, true},       // energy of the current run
    {GROUP_INDOOR, 0x1E, true},    // indoor run hours
    {GROUP_OUTDOOR, 0x80, false},  // outdoor air
    {GROUP_ANY, 0x82, false},      // outdoor coil (THO-R1)
    {GROUP_OUTDOOR, 0x81, false},  // outdoor coil, finer reading
    {GROUP_ANY, 0x11, false},      // compressor frequency
    {GROUP_ANY, 0x90, false},      // current
    {GROUP_ANY, 0x85, false},      // discharge pipe
    {GROUP_ANY, 0xB1, false},      // discharge superheat
    {GROUP_ANY, 0x13, false},      // expansion valve
    {GROUP_OUTDOOR, 0x1F, false},  // outdoor fan step
    {GROUP_ANY, 0x7C, false},      // compressor protection state
    {GROUP_OUTDOOR, 0x1E, false},  // compressor run hours
};

// Outdoor item 0x21 is silent mode: written by the board, and pushed by the AC unasked when it changes.
static constexpr uint8_t ITEM_SILENT = 0x21;

static constexpr uint32_t ANSWER_TIMEOUT_MS = 6000;
static constexpr uint32_t STALE_MS = 5 * 60 * 1000;
static constexpr uint32_t NO_FRAME_MS = 5000;
// The current is read as amperes; power and energy assume this voltage (so they are VA rather than W).
static constexpr float VOLTAGE = 230.0f;

static float indoor_air(uint8_t raw) { return INDOOR_AIR_TENTHS[raw] / 10.0f; }
static float outdoor_air(uint8_t raw) { return OUTDOOR_AIR_TENTHS[raw] / 10.0f; }

// Thermistor in a divider: byte = 367 * Rs / (Rs + R(T)), R(T) = 5200 * exp(3900 * (1/T - 1/298.15)). Fitted on an
// SRK20/35ZS-WF by the author of the Wi-Fi module reference, not MHI's. Rs = 1912 indoors, 1230 outdoors.
static float coil(float raw, float series) {
  if (raw <= 0.0f || raw >= 367.0f)
    return NAN;
  const float resistance = series * (367.0f / raw - 1.0f);
  return 1.0f / (1.0f / 298.15f + logf(resistance / 5200.0f) / 3900.0f) - 273.15f;
}
static constexpr float INDOOR_SERIES = 1912.0f;
static constexpr float OUTDOOR_SERIES = 1230.0f;

bool State::operator==(const State &other) const {
  return this->power == other.power && this->mode == other.mode && this->fan == other.fan &&
         this->target_temperature == other.target_temperature && this->room_temperature == other.room_temperature &&
         this->vertical_vanes == other.vertical_vanes && this->horizontal_vanes == other.horizontal_vanes &&
         this->three_d_auto == other.three_d_auto && this->hot_start == other.hot_start &&
         this->compressor == other.compressor && this->compressor_demand == other.compressor_demand &&
         this->defrost == other.defrost && this->heating == other.heating;
}

void MhiComponent::setup() {
  // The board's frame at rest: no set-bits, no request, own room sensor (DB3 = 0xFF).
  this->frame_.fill(0x00);
  this->frame_[SB0] = this->long_frame_ ? 0xAA : 0xA9;
  this->frame_[SB2] = 0x07;
  this->frame_[DB3] = 0xFF;
  this->frame_[DB10] = 0xFF;
  this->frame_[DB11] = 0xFF;
  this->frame_[DB12] = 0xFF;
  this->frame_[DB13] = 0x0F;
  std::fill(this->frame_.begin() + 29, this->frame_.begin() + CBL2, 0xFF);  // DB23-DB26

#ifdef USE_SENSOR
  for (uint8_t i = 0; i < ITEM_COUNT; i++) {
    if (this->sensor_(static_cast<Item>(i)) != nullptr)
      this->wanted_ |= 1u << i;
  }
  if (this->power_sensor_ != nullptr || this->energy_sensor_ != nullptr)
    this->wanted_ |= 1u << ITEM_CURRENT;
  if (this->external_temperature_sensor_ != nullptr) {
    this->external_temperature_sensor_->add_on_state_callback(
        [this](float value) { this->set_external_temperature(value); });
  }
#endif
#ifdef USE_SWITCH
  if (this->silent_mode_switch_ != nullptr)
    this->wanted_ |= 1u << ITEM_FLAGS;
#endif

  if (!this->bus_.start(this->mosi_pin_, this->miso_pin_, this->clk_pin_)) {
    this->mark_failed();
    return;
  }
  this->commit_();

#ifdef USE_SWITCH
  // Active unless the switch's restore mode says otherwise.
  if (this->active_mode_switch_ != nullptr) {
    this->active_mode_switch_->restore(true);
  }
#endif
}

void MhiComponent::dump_config() {
  ESP_LOGCONFIG(TAG,
                "MHI:\n"
                "  MOSI pin: GPIO%u\n"
                "  MISO pin: GPIO%u\n"
                "  CLK pin: GPIO%u\n"
                "  Frame: %u bytes",
                this->mosi_pin_, this->miso_pin_, this->clk_pin_,
                static_cast<unsigned>(this->long_frame_ ? FRAME_LEN_LONG : FRAME_LEN_SHORT));
  if (this->is_failed()) {
    ESP_LOGE(TAG, "  Could not start the SPI peripheral or the RMT channel");
  }
}

void MhiComponent::loop() {
  const uint32_t now = millis();
  Received received;
  while (this->bus_.receive(received)) {
    this->handle_frame_(received);
    this->last_frame_at_ = now;
  }
  if (now - this->last_frame_at_ > NO_FRAME_MS) {
    this->status_set_warning(LOG_STR("No frames from the AC"));
  } else {
    this->status_clear_warning();
  }

  const uint32_t errors = this->bus_.frame_errors();
  if (errors != this->last_frame_errors_) {
    if (errors != 0) {
      ESP_LOGW(TAG, "Frame errors: %" PRIu32, errors);
    }
    this->last_frame_errors_ = errors;
#ifdef USE_SENSOR
    if (this->frame_errors_sensor_ != nullptr)
      this->frame_errors_sensor_->publish_state(errors);
#endif
  }

  this->request_next_();
  this->expire_items_();
}

void MhiComponent::clear_writes_() {
  for (uint8_t i : {DB0, DB1, DB2, DB6, DB9, DB16, DB17})
    this->frame_[i] = 0x00;
  this->frame_[DB10] = 0xFF;
}

void MhiComponent::commit_() {
  // While passive the bus sends nothing, and a command given meanwhile must not be applied later.
  if (!this->active_)
    this->clear_writes_();
  this->sequence_++;
  if (this->sequence_ == 0)
    this->sequence_ = 1;
  this->bus_.set_frame(this->frame_, this->sequence_);
}

void MhiComponent::handle_frame_(const Received &received) {
  const Frame &f = received.frame;

  // The AC has the board's frame: clear the set-bits and the request so they are not applied again.
  if (received.sent_sequence == this->sequence_) {
    this->clear_writes_();
    this->commit_();
  }

  State s;
  s.power = f[DB0] & 0x01;
  s.mode = (f[DB0] >> 2) & 0x07;
  // DB6 bit 6 is the high speed on older units.
  s.fan = (f[DB6] & 0x40) ? static_cast<uint8_t>(FAN_HIGH) : static_cast<uint8_t>(f[DB1] & 0x07);
  s.target_temperature = (f[DB2] & 0x7F) / 2.0f;
  // DB3 flickers by one count between alternate frames: average the last two.
  s.room_temperature =
      this->has_state_ ? (indoor_air(f[DB3]) + indoor_air(this->last_db3_)) / 2.0f : indoor_air(f[DB3]);
  this->last_db3_ = f[DB3];
  s.vertical_vanes =
      (f[DB0] & 0x40) ? static_cast<uint8_t>(VERTICAL_SWING) : static_cast<uint8_t>((f[DB1] >> 4) & 0x03);
  if (received.length == FRAME_LEN_LONG) {
    const uint8_t position = f[DB16] & 0x07;
    s.horizontal_vanes =
        (f[DB17] & 0x01) || position > HORIZONTAL_SPOT ? static_cast<uint8_t>(HORIZONTAL_SWING) : position;
    s.three_d_auto = f[DB17] & 0x04;
  }
  s.hot_start = f[DB6] & 0x01;
  s.defrost = f[DB7] & 0x01;
  s.compressor_demand = f[DB7] & 0x02;
  s.heating = f[DB13] & 0x02;
  s.compressor = f[DB13] & 0x04;

  if (!this->has_state_ || !(s == this->state_)) {
    const State old = this->state_;
    const bool first = !this->has_state_;
    this->state_ = s;
    this->has_state_ = true;
    this->publish_state_(old, first);
  }

  if (f[DB9] != 0xFF)
    this->handle_answer_(f[DB9], f[DB6] & 0x80, f[DB10], f[DB11], f[DB12]);
}

void MhiComponent::publish_state_(const State &old, bool first) {
  const State &s = this->state_;
  // Each entity only when its own field changed.
#ifdef USE_BINARY_SENSOR
  const auto binary = [first](binary_sensor::BinarySensor *entity, bool was, bool is) {
    if (entity != nullptr && (first || was != is))
      entity->publish_state(is);
  };
  binary(this->hot_start_binary_sensor_, old.hot_start, s.hot_start);
  binary(this->compressor_binary_sensor_, old.compressor, s.compressor);
  binary(this->compressor_demand_binary_sensor_, old.compressor_demand, s.compressor_demand);
  binary(this->defrost_binary_sensor_, old.defrost, s.defrost);
  binary(this->heating_binary_sensor_, old.heating, s.heating);
#endif
#ifdef USE_SELECT
  if (this->vertical_vanes_select_ != nullptr && (first || old.vertical_vanes != s.vertical_vanes))
    this->vertical_vanes_select_->publish_state(static_cast<size_t>(s.vertical_vanes));
  if (this->horizontal_vanes_select_ != nullptr && (first || old.horizontal_vanes != s.horizontal_vanes))
    this->horizontal_vanes_select_->publish_state(static_cast<size_t>(s.horizontal_vanes));
#endif
#ifdef USE_SWITCH
  if (this->three_d_auto_switch_ != nullptr && (first || old.three_d_auto != s.three_d_auto))
    this->three_d_auto_switch_->publish_state(s.three_d_auto);
#endif
  this->state_callback_.call();
}

bool MhiComponent::item_wanted_(Item item) const { return this->wanted_ & (1u << item); }

void MhiComponent::request_next_() {
  if (!this->active_ || this->wanted_ == 0)
    return;
  const uint32_t now = millis();
  if (this->pending_item_ != ITEM_COUNT) {
    if (now - this->pending_since_ < ANSWER_TIMEOUT_MS)
      return;
    ESP_LOGD(TAG, "No answer to item %02X", ITEMS[this->pending_item_].number);
    this->pending_item_ = ITEM_COUNT;
  }
  // A write through the operation-data slot (silent mode) has not gone out yet.
  if (this->frame_[DB9] != 0x00)
    return;

  // When power or energy is wanted, every other request is the current, so the integration stays close.
  Item item = ITEM_COUNT;
  const bool energy = this->item_wanted_(ITEM_CURRENT);
  if (energy && this->current_turn_) {
    item = ITEM_CURRENT;
  } else {
    for (uint8_t i = 0; i < ITEM_COUNT; i++) {
      const uint8_t candidate = (this->next_item_ + i) % ITEM_COUNT;
      if (this->item_wanted_(static_cast<Item>(candidate))) {
        item = static_cast<Item>(candidate);
        this->next_item_ = (candidate + 1) % ITEM_COUNT;
        break;
      }
    }
  }
  this->current_turn_ = !this->current_turn_;
  if (item == ITEM_COUNT)
    return;

  // Only ever a read: DB10-DB12 stay FF FF FF (a request with DB10 = 00 is a write).
  this->frame_[DB6] = ITEMS[item].group;
  this->frame_[DB9] = ITEMS[item].number;
  this->frame_[DB10] = 0xFF;
  this->frame_[DB11] = 0xFF;
  this->frame_[DB12] = 0xFF;
  this->commit_();
  this->pending_item_ = item;
  this->pending_since_ = now;
}

void MhiComponent::handle_answer_(uint8_t number, bool indoor, uint8_t db10, uint8_t db11, uint8_t db12) {
  // An empty answer (FF FF FF).
  if (db10 == 0xFF)
    return;
  // The AC may repeat an answer over several frames: take it once, unless it answers the item asked for.
  const std::array<uint8_t, 5> answer{number, static_cast<uint8_t>(indoor), db10, db11, db12};
  const bool repeat = answer == this->last_answer_;
  this->last_answer_ = answer;

  if (number == ITEM_SILENT && !indoor) {
    if (repeat)
      return;
#ifdef USE_SWITCH
    if (this->silent_mode_switch_ != nullptr && (db10 == 0x10 || db10 == 0x11))
      this->silent_mode_switch_->publish_state(db10 == 0x11);
#endif
    return;
  }

  for (uint8_t i = 0; i < ITEM_COUNT; i++) {
    if (ITEMS[i].number != number || ITEMS[i].indoor != indoor)
      continue;
    const Item item = static_cast<Item>(i);
    if (this->pending_item_ == item) {
      this->pending_item_ = ITEM_COUNT;
    } else if (repeat) {
      return;
    }
    if (!this->item_wanted_(item))
      return;
    this->answered_at_[item] = millis();
    this->handle_item_(item, db10, db11, db12);
    return;
  }
}

#ifdef USE_SENSOR
sensor::Sensor *MhiComponent::sensor_(Item item) const {
  switch (item) {
    case ITEM_INTERNAL_SETPOINT:
      return this->internal_setpoint_sensor_;
    case ITEM_RETURN_AIR:
      return this->return_air_temperature_sensor_;
    case ITEM_INDOOR_U_BEND:
      return this->indoor_u_bend_temperature_sensor_;
    case ITEM_INDOOR_GAS_HEADER:
      return this->indoor_gas_header_temperature_sensor_;
    case ITEM_HUMIDITY:
      return this->humidity_sensor_;
    case ITEM_INDOOR_FAN_STEP:
      return this->indoor_fan_step_sensor_;
    case ITEM_RUN_ENERGY:
      return this->run_energy_sensor_;
    case ITEM_INDOOR_RUN_HOURS:
      return this->indoor_run_hours_sensor_;
    case ITEM_OUTDOOR_AIR:
      return this->outdoor_air_temperature_sensor_;
    case ITEM_OUTDOOR_COIL:
      return this->outdoor_coil_temperature_sensor_;
    case ITEM_OUTDOOR_COIL_FINE:
      return this->outdoor_coil_fine_temperature_sensor_;
    case ITEM_COMPRESSOR_FREQUENCY:
      return this->compressor_frequency_sensor_;
    case ITEM_CURRENT:
      return this->current_sensor_;
    case ITEM_DISCHARGE_PIPE:
      return this->discharge_pipe_temperature_sensor_;
    case ITEM_DISCHARGE_SUPERHEAT:
      return this->discharge_superheat_sensor_;
    case ITEM_EXPANSION_VALVE:
      return this->expansion_valve_sensor_;
    case ITEM_OUTDOOR_FAN_STEP:
      return this->outdoor_fan_step_sensor_;
    case ITEM_PROTECTION_STATE:
      return this->protection_state_sensor_;
    case ITEM_COMPRESSOR_RUN_HOURS:
      return this->compressor_run_hours_sensor_;
    default:
      return nullptr;
  }
}
#endif

float MhiComponent::decode_(Item item, uint8_t db10, uint8_t db11, uint8_t db12) {
  switch (item) {
    case ITEM_INTERNAL_SETPOINT:
      return (db11 & 0x7F) / 2.0f;
    case ITEM_RETURN_AIR:
      return indoor_air(db11);
    case ITEM_INDOOR_U_BEND:
    case ITEM_INDOOR_GAS_HEADER:
      return coil(db11, INDOOR_SERIES);
    case ITEM_HUMIDITY:
      // 30 is the sensor's floor ("30 % or less"); 0 is a broken wire.
      return (db11 == 0 || db11 > 100) ? NAN : db11;
    case ITEM_INDOOR_FAN_STEP:
    case ITEM_OUTDOOR_FAN_STEP:
      return db10 & 0x0F;
    case ITEM_RUN_ENERGY:
      return ((db12 << 8) | db11) / 4.0f;
    case ITEM_INDOOR_RUN_HOURS:
    case ITEM_COMPRESSOR_RUN_HOURS:
      return db11 * 100.0f;
    case ITEM_OUTDOOR_AIR:
      return outdoor_air(db11);
    case ITEM_OUTDOOR_COIL:
      return coil(db11, OUTDOOR_SERIES);
    case ITEM_OUTDOOR_COIL_FINE:
      // About three counts per count of item 82 on an SRK35ZS-W: out81 = 2.849 * out82 + 107.6 (27 pairs, 2026-12-20).
      return coil((db11 - 107.6f) / 2.849f, OUTDOOR_SERIES);
    case ITEM_COMPRESSOR_FREQUENCY:
      return (db10 & 0x0F) * 25.6f + db11 * 0.1f;
    case ITEM_CURRENT:
      return db11 * 14.0f / 51.0f;
    case ITEM_DISCHARGE_PIPE:
      // Below 0x12 the sensor reads "30 °C or colder".
      return db11 < 0x12 ? 30.0f : db11 / 2.0f + 32.0f;
    case ITEM_DISCHARGE_SUPERHEAT:
      return db11 / 2.0f;
    case ITEM_EXPANSION_VALVE:
      return (db12 << 8) | db11;
    case ITEM_PROTECTION_STATE:
      return db11;
    default:
      return NAN;
  }
}

void MhiComponent::handle_item_(Item item, uint8_t db10, uint8_t db11, uint8_t db12) {
  if (item == ITEM_FLAGS) {
#ifdef USE_SWITCH
    if (this->silent_mode_switch_ != nullptr)
      this->silent_mode_switch_->publish_state(db11 & 0x20);
#endif
    return;
  }
  const float value = MhiComponent::decode_(item, db10, db11, db12);
  if (item == ITEM_CURRENT)
    this->update_energy_(value);
#ifdef USE_SENSOR
  if (auto *target = this->sensor_(item))
    target->publish_state(value);
#endif
}

void MhiComponent::update_energy_(float current) {
  const uint32_t now = millis();
  if (!std::isnan(this->power_))
    this->energy_ += this->power_ * (now - this->power_at_) / 3.6e9f;  // W * ms -> kWh
  this->power_ = current * VOLTAGE;
  this->power_at_ = now;
#ifdef USE_SENSOR
  if (this->power_sensor_ != nullptr)
    this->power_sensor_->publish_state(this->power_);
  if (this->energy_sensor_ != nullptr)
    this->energy_sensor_->publish_state(this->energy_);
#endif
}

void MhiComponent::expire_items_() {
  const uint32_t now = millis();
  for (uint8_t i = 0; i < ITEM_COUNT; i++) {
    if (this->answered_at_[i] == 0 || now - this->answered_at_[i] < STALE_MS)
      continue;
    const Item item = static_cast<Item>(i);
    ESP_LOGW(TAG, "Item %02X unanswered for %" PRIu32 " s", ITEMS[i].number, STALE_MS / 1000);
    this->answered_at_[i] = 0;
    if (item == ITEM_CURRENT) {
      // Stop integrating on an old value.
      this->power_ = NAN;
#ifdef USE_SENSOR
      if (this->power_sensor_ != nullptr)
        this->power_sensor_->publish_state(NAN);
#endif
    }
#ifdef USE_SENSOR
    if (auto *target = this->sensor_(item))
      target->publish_state(NAN);
#endif
  }
}

void MhiComponent::set_power(bool on) {
  this->frame_[DB0] = (this->frame_[DB0] & ~0x01) | (on ? 0x01 : 0x00) | 0x02;
  this->commit_();
}

void MhiComponent::set_mode(Mode mode) {
  this->frame_[DB0] = (this->frame_[DB0] & ~0x1C) | (mode << 2) | 0x20;
  this->commit_();
}

void MhiComponent::set_target_temperature(float temperature) {
  const float clamped = std::clamp(temperature, 0.0f, 30.0f);
  this->frame_[DB2] = static_cast<uint8_t>(lroundf(clamped * 2.0f)) | 0x80;
  this->commit_();
}

void MhiComponent::set_fan(Fan fan) {
  this->frame_[DB1] = (this->frame_[DB1] & ~0x07) | fan | 0x08;
  this->commit_();
}

void MhiComponent::set_vertical_vanes(size_t index) {
  if (index > VERTICAL_SWING)
    return;
  // A position overrides 3D Auto, which moves both vanes itself.
  if (this->state_.three_d_auto)
    this->frame_[DB17] = (this->frame_[DB17] & ~0x04) | 0x08;
  this->frame_[DB0] = (this->frame_[DB0] & ~0x40) | 0x80;
  this->frame_[DB1] &= ~0xB0;
  if (index == VERTICAL_SWING) {
    this->frame_[DB0] |= 0x40;
  } else {
    this->frame_[DB1] |= 0x80 | (index << 4);
  }
  this->commit_();
}

void MhiComponent::set_horizontal_vanes(size_t index) {
  if (index > HORIZONTAL_SWING)
    return;
  this->frame_[DB17] |= 0x02;
  if (this->state_.three_d_auto)
    this->frame_[DB17] = (this->frame_[DB17] & ~0x04) | 0x08;
  if (index == HORIZONTAL_SWING) {
    this->frame_[DB17] |= 0x01;
  } else {
    this->frame_[DB17] &= ~0x01;
    this->frame_[DB16] = (this->frame_[DB16] & ~0x07) | 0x10 | index;
  }
  this->commit_();
}

void MhiComponent::set_three_d_auto(bool on) {
  this->frame_[DB17] = (this->frame_[DB17] & ~0x04) | (on ? 0x04 : 0x00) | 0x08;
  this->commit_();
}

void MhiComponent::set_silent_mode(bool on) {
  // The one write through the operation-data slot: item 0x21 with DB10 = 01 (on) or 00 (off).
  this->frame_[DB6] = 0x00;
  this->frame_[DB9] = ITEM_SILENT;
  this->frame_[DB10] = on ? 0x01 : 0x00;
  this->pending_item_ = ITEM_COUNT;
  this->commit_();
}

void MhiComponent::set_external_temperature(float temperature) {
  uint8_t raw = 0xFF;
  if (!std::isnan(temperature)) {
    // The first byte the AC reads as this temperature or warmer, through the same table it reports DB3 with.
    const int tenths = lroundf(temperature * 10.0f);
    raw = 0xFE;
    for (uint8_t i = 0; i < 0xFE; i++) {
      if (INDOOR_AIR_TENTHS[i] >= tenths) {
        raw = i;
        break;
      }
    }
  }
  this->frame_[DB3] = raw;
  this->commit_();
}

void MhiComponent::set_active_mode(bool active) {
  this->active_ = active;
  this->pending_item_ = ITEM_COUNT;
  this->commit_();
  this->bus_.set_active(active);
}

}  // namespace esphome::mhi

#endif  // USE_ESP32
