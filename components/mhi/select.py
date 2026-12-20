import esphome.codegen as cg
from esphome.components import select
import esphome.config_validation as cv
from esphome.types import ConfigType

from . import CONF_MHI_ID, MHI_DEVICE_SCHEMA

DEPENDENCIES = ["mhi"]

CONF_VERTICAL_VANES = "vertical_vanes"
CONF_HORIZONTAL_VANES = "horizontal_vanes"

# In the order of the VerticalVanes and HorizontalVanes enums.
VERTICAL_OPTIONS = ["Up", "Up/Center", "Center/Down", "Down", "Swing"]
HORIZONTAL_OPTIONS = [
    "Left",
    "Left/Center",
    "Center",
    "Center/Right",
    "Right",
    "Wide",
    "Spot",
    "Swing",
]

CONFIG_SCHEMA = cv.Schema(
    {
        cv.Optional(CONF_VERTICAL_VANES): select.select_schema(
            select.ApplySelect, icon="mdi:arrow-up-down"
        ),
        cv.Optional(CONF_HORIZONTAL_VANES): select.select_schema(
            select.ApplySelect, icon="mdi:arrow-left-right"
        ),
    }
).extend(MHI_DEVICE_SCHEMA)


async def to_code(config: ConfigType) -> None:
    hub = await cg.get_variable(config[CONF_MHI_ID])
    selects = select.sub_selects(config, parent=hub)
    # The AC reports the new position in its next frame, which publishes it.
    await selects(
        CONF_VERTICAL_VANES,
        hub.set_vertical_vanes_select,
        options=VERTICAL_OPTIONS,
        apply="set_vertical_vanes(index)",
    )
    await selects(
        CONF_HORIZONTAL_VANES,
        hub.set_horizontal_vanes_select,
        options=HORIZONTAL_OPTIONS,
        apply="set_horizontal_vanes(index)",
    )
