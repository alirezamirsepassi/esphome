import esphome.codegen as cg
from esphome.components import climate
from esphome.types import ConfigType

from . import CONF_MHI_ID, MHI_DEVICE_SCHEMA, MhiComponent, mhi_ns

DEPENDENCIES = ["mhi"]

MhiClimate = mhi_ns.class_(
    "MhiClimate", climate.Climate, cg.Component, cg.Parented.template(MhiComponent)
)

CONFIG_SCHEMA = climate.climate_schema(MhiClimate).extend(MHI_DEVICE_SCHEMA)


async def to_code(config: ConfigType) -> None:
    var = await climate.new_climate(config)
    await cg.register_component(var, config)
    await cg.register_parented(var, config[CONF_MHI_ID])
