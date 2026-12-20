import esphome.codegen as cg
from esphome.components import switch
import esphome.config_validation as cv
from esphome.const import ENTITY_CATEGORY_CONFIG
from esphome.types import ConfigType

from . import CONF_MHI_ID, MHI_DEVICE_SCHEMA

DEPENDENCIES = ["mhi"]

CONF_ACTIVE_MODE = "active_mode"
CONF_SILENT_MODE = "silent_mode"
CONF_THREE_D_AUTO = "three_d_auto"

CONFIG_SCHEMA = cv.Schema(
    {
        # Off: the board only listens. The AC switches itself off a few minutes after a controller that was active
        # goes quiet, and its remote's timers do not work while one is active.
        cv.Optional(CONF_ACTIVE_MODE): switch.switch_schema(
            switch.ApplySwitch,
            entity_category=ENTITY_CATEGORY_CONFIG,
            icon="mdi:connection",
            default_restore_mode="RESTORE_DEFAULT_ON",
        ),
        # The outdoor unit's silent mode; the AC keeps it across power-off.
        cv.Optional(CONF_SILENT_MODE): switch.switch_schema(
            switch.ApplySwitch,
            icon="mdi:fan-chevron-down",
            default_restore_mode="DISABLED",
        ),
        cv.Optional(CONF_THREE_D_AUTO): switch.switch_schema(
            switch.ApplySwitch,
            icon="mdi:arrow-all",
            default_restore_mode="DISABLED",
        ),
    }
).extend(MHI_DEVICE_SCHEMA)


async def to_code(config: ConfigType) -> None:
    hub = await cg.get_variable(config[CONF_MHI_ID])
    switches = switch.sub_switches(config, parent=hub)
    await switches(
        CONF_ACTIVE_MODE,
        hub.set_active_mode_switch,
        apply="set_active_mode(state)",
        publish="after",
    )
    # These two publish when the AC reports the change.
    await switches(
        CONF_SILENT_MODE, hub.set_silent_mode_switch, apply="set_silent_mode(state)"
    )
    await switches(
        CONF_THREE_D_AUTO, hub.set_three_d_auto_switch, apply="set_three_d_auto(state)"
    )
