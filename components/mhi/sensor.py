import esphome.codegen as cg
from esphome.components import sensor
import esphome.config_validation as cv
from esphome.const import (
    CONF_CURRENT,
    CONF_ENERGY,
    CONF_HUMIDITY,
    CONF_POWER,
    DEVICE_CLASS_APPARENT_POWER,
    DEVICE_CLASS_CURRENT,
    DEVICE_CLASS_DURATION,
    DEVICE_CLASS_ENERGY,
    DEVICE_CLASS_FREQUENCY,
    DEVICE_CLASS_HUMIDITY,
    DEVICE_CLASS_TEMPERATURE,
    DEVICE_CLASS_TEMPERATURE_DELTA,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    STATE_CLASS_TOTAL_INCREASING,
    UNIT_AMPERE,
    UNIT_CELSIUS,
    UNIT_HERTZ,
    UNIT_HOUR,
    UNIT_KELVIN,
    UNIT_KILOWATT_HOURS,
    UNIT_PERCENT,
    UNIT_PULSES,
    UNIT_VOLT_AMPS,
)
from esphome.types import ConfigType

from . import CONF_MHI_ID, MHI_DEVICE_SCHEMA

DEPENDENCIES = ["mhi"]

CONF_FRAME_ERRORS = "frame_errors"
CONF_INTERNAL_SETPOINT = "internal_setpoint"
CONF_RETURN_AIR_TEMPERATURE = "return_air_temperature"
CONF_INDOOR_U_BEND_TEMPERATURE = "indoor_u_bend_temperature"
CONF_INDOOR_GAS_HEADER_TEMPERATURE = "indoor_gas_header_temperature"
CONF_INDOOR_FAN_STEP = "indoor_fan_step"
CONF_RUN_ENERGY = "run_energy"
CONF_INDOOR_RUN_HOURS = "indoor_run_hours"
CONF_OUTDOOR_AIR_TEMPERATURE = "outdoor_air_temperature"
CONF_OUTDOOR_COIL_TEMPERATURE = "outdoor_coil_temperature"
CONF_OUTDOOR_COIL_FINE_TEMPERATURE = "outdoor_coil_fine_temperature"
CONF_COMPRESSOR_FREQUENCY = "compressor_frequency"
CONF_DISCHARGE_PIPE_TEMPERATURE = "discharge_pipe_temperature"
CONF_DISCHARGE_SUPERHEAT = "discharge_superheat"
CONF_EXPANSION_VALVE = "expansion_valve"
CONF_OUTDOOR_FAN_STEP = "outdoor_fan_step"
CONF_PROTECTION_STATE = "protection_state"
CONF_COMPRESSOR_RUN_HOURS = "compressor_run_hours"


def _temperature(decimals: int = 1, **kwargs) -> cv.Schema:
    return sensor.sensor_schema(
        unit_of_measurement=UNIT_CELSIUS,
        accuracy_decimals=decimals,
        device_class=DEVICE_CLASS_TEMPERATURE,
        state_class=STATE_CLASS_MEASUREMENT,
        **kwargs,
    )


def _diagnostic(**kwargs) -> cv.Schema:
    return sensor.sensor_schema(
        accuracy_decimals=0,
        state_class=STATE_CLASS_MEASUREMENT,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        **kwargs,
    )


def _run_hours() -> cv.Schema:
    return sensor.sensor_schema(
        unit_of_measurement=UNIT_HOUR,
        accuracy_decimals=0,
        device_class=DEVICE_CLASS_DURATION,
        state_class=STATE_CLASS_TOTAL_INCREASING,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    )


SENSORS = {
    CONF_FRAME_ERRORS: _diagnostic(icon="mdi:alert-circle-outline"),
    # The setpoint the unit regulates to: +2 °C in heating, +1 °C more with 3D Auto, -1 °C in economy.
    CONF_INTERNAL_SETPOINT: _temperature(entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    CONF_RETURN_AIR_TEMPERATURE: _temperature(),
    CONF_INDOOR_U_BEND_TEMPERATURE: _temperature(
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC
    ),
    CONF_INDOOR_GAS_HEADER_TEMPERATURE: _temperature(
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC
    ),
    # 30 means "30 % or less".
    CONF_HUMIDITY: sensor.sensor_schema(
        unit_of_measurement=UNIT_PERCENT,
        accuracy_decimals=0,
        device_class=DEVICE_CLASS_HUMIDITY,
        state_class=STATE_CLASS_MEASUREMENT,
    ),
    CONF_INDOOR_FAN_STEP: _diagnostic(icon="mdi:fan"),
    # The unit's own counter for the current run, in 0.25 kWh steps; resets at power-on, which total_increasing
    # reads as a new cycle.
    CONF_RUN_ENERGY: sensor.sensor_schema(
        unit_of_measurement=UNIT_KILOWATT_HOURS,
        accuracy_decimals=2,
        device_class=DEVICE_CLASS_ENERGY,
        state_class=STATE_CLASS_TOTAL_INCREASING,
    ),
    CONF_INDOOR_RUN_HOURS: _run_hours(),
    CONF_OUTDOOR_AIR_TEMPERATURE: _temperature(),
    CONF_OUTDOOR_COIL_TEMPERATURE: _temperature(
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC
    ),
    CONF_OUTDOOR_COIL_FINE_TEMPERATURE: _temperature(
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC
    ),
    CONF_COMPRESSOR_FREQUENCY: sensor.sensor_schema(
        unit_of_measurement=UNIT_HERTZ,
        accuracy_decimals=1,
        device_class=DEVICE_CLASS_FREQUENCY,
        state_class=STATE_CLASS_MEASUREMENT,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    ),
    CONF_CURRENT: sensor.sensor_schema(
        unit_of_measurement=UNIT_AMPERE,
        accuracy_decimals=1,
        device_class=DEVICE_CLASS_CURRENT,
        state_class=STATE_CLASS_MEASUREMENT,
    ),
    # Current x 230 V.
    CONF_POWER: sensor.sensor_schema(
        unit_of_measurement=UNIT_VOLT_AMPS,
        accuracy_decimals=0,
        device_class=DEVICE_CLASS_APPARENT_POWER,
        state_class=STATE_CLASS_MEASUREMENT,
    ),
    # Power integrated over time since boot.
    CONF_ENERGY: sensor.sensor_schema(
        unit_of_measurement=UNIT_KILOWATT_HOURS,
        accuracy_decimals=3,
        device_class=DEVICE_CLASS_ENERGY,
        state_class=STATE_CLASS_TOTAL_INCREASING,
    ),
    CONF_DISCHARGE_PIPE_TEMPERATURE: _temperature(
        decimals=1, entity_category=ENTITY_CATEGORY_DIAGNOSTIC
    ),
    CONF_DISCHARGE_SUPERHEAT: sensor.sensor_schema(
        unit_of_measurement=UNIT_KELVIN,
        accuracy_decimals=1,
        device_class=DEVICE_CLASS_TEMPERATURE_DELTA,
        state_class=STATE_CLASS_MEASUREMENT,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    ),
    CONF_EXPANSION_VALVE: _diagnostic(
        unit_of_measurement=UNIT_PULSES, icon="mdi:valve"
    ),
    CONF_OUTDOOR_FAN_STEP: _diagnostic(icon="mdi:fan"),
    # MHI's compressor protection number; 0 is normal, 4 (heating) and 8 (anti-frost) are routine.
    CONF_PROTECTION_STATE: _diagnostic(icon="mdi:shield-alert-outline"),
    CONF_COMPRESSOR_RUN_HOURS: _run_hours(),
}

CONFIG_SCHEMA = cv.Schema(
    {cv.Optional(key): schema for key, schema in SENSORS.items()}
).extend(MHI_DEVICE_SCHEMA)


async def to_code(config: ConfigType) -> None:
    hub = await cg.get_variable(config[CONF_MHI_ID])
    sensors = sensor.sub_sensors(config)
    for key in SENSORS:
        await sensors(key, getattr(hub, f"set_{key}_sensor"))
