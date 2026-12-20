import esphome.codegen as cg
from esphome.components import binary_sensor
import esphome.config_validation as cv
from esphome.const import (
    DEVICE_CLASS_HEAT,
    DEVICE_CLASS_RUNNING,
    ENTITY_CATEGORY_DIAGNOSTIC,
)
from esphome.types import ConfigType

from . import CONF_MHI_ID, MHI_DEVICE_SCHEMA

DEPENDENCIES = ["mhi"]

CONF_HOT_START = "hot_start"
CONF_COMPRESSOR = "compressor"
CONF_COMPRESSOR_DEMAND = "compressor_demand"
CONF_DEFROST = "defrost"
CONF_HEATING = "heating"

CONFIG_SCHEMA = cv.Schema(
    {
        # Frame DB6 bit 0: the indoor fan is held back after a heating start until the coil is warm.
        cv.Optional(CONF_HOT_START): binary_sensor.binary_sensor_schema(
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC, icon="mdi:fan-clock"
        ),
        # DB13 bit 2.
        cv.Optional(CONF_COMPRESSOR): binary_sensor.binary_sensor_schema(
            device_class=DEVICE_CLASS_RUNNING,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        # DB7 bit 1: this indoor unit calls for the compressor.
        cv.Optional(CONF_COMPRESSOR_DEMAND): binary_sensor.binary_sensor_schema(
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC
        ),
        # DB7 bit 0.
        cv.Optional(CONF_DEFROST): binary_sensor.binary_sensor_schema(
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC, icon="mdi:snowflake-melt"
        ),
        # DB13 bit 1.
        cv.Optional(CONF_HEATING): binary_sensor.binary_sensor_schema(
            device_class=DEVICE_CLASS_HEAT,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
    }
).extend(MHI_DEVICE_SCHEMA)


async def to_code(config: ConfigType) -> None:
    hub = await cg.get_variable(config[CONF_MHI_ID])
    sensors = binary_sensor.sub_binary_sensors(config)
    for key in (
        CONF_HOT_START,
        CONF_COMPRESSOR,
        CONF_COMPRESSOR_DEMAND,
        CONF_DEFROST,
        CONF_HEATING,
    ):
        await sensors(key, getattr(hub, f"set_{key}_binary_sensor"))
