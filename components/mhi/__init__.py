"""Mitsubishi Heavy Industries (MHI) air conditioners on their CNS service socket."""

from esphome import pins
import esphome.codegen as cg
from esphome.components import esp32, esp32_rmt, sensor
from esphome.components.esp32 import include_builtin_idf_component
import esphome.config_validation as cv
from esphome.const import CONF_CLK_PIN, CONF_ID, CONF_MISO_PIN, CONF_MOSI_PIN
from esphome.types import ConfigType

CODEOWNERS = ["@alirezamirsepassi"]
DOMAIN = "mhi"

CONF_MHI_ID = "mhi_id"
CONF_LONG_FRAME = "long_frame"
CONF_EXTERNAL_TEMPERATURE_SENSOR = "external_temperature_sensor"

mhi_ns = cg.esphome_ns.namespace(DOMAIN)
MhiComponent = mhi_ns.class_("MhiComponent", cg.Component)

CONFIG_SCHEMA = cv.All(
    cv.only_on_esp32,
    esp32.only_on_variant(
        unsupported=list(esp32_rmt.VARIANTS_NO_RMT), msg_prefix="mhi"
    ),
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(MhiComponent),
            cv.Required(CONF_MOSI_PIN): pins.internal_gpio_input_pin_number,
            cv.Required(CONF_MISO_PIN): pins.internal_gpio_output_pin_number,
            cv.Required(CONF_CLK_PIN): pins.internal_gpio_input_pin_number,
            # 33-byte frames (ZS-W and later); false for the 20-byte frames of older units.
            cv.Optional(CONF_LONG_FRAME, default=True): cv.boolean,
            cv.Optional(CONF_EXTERNAL_TEMPERATURE_SENSOR): cv.use_id(sensor.Sensor),
        }
    ).extend(cv.COMPONENT_SCHEMA),
)

MHI_DEVICE_SCHEMA = cv.Schema({cv.GenerateID(CONF_MHI_ID): cv.use_id(MhiComponent)})


async def to_code(config: ConfigType) -> None:
    include_builtin_idf_component("esp_driver_rmt")
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(
        var.set_pins(config[CONF_MOSI_PIN], config[CONF_MISO_PIN], config[CONF_CLK_PIN])
    )
    cg.add(var.set_long_frame(config[CONF_LONG_FRAME]))
    if CONF_EXTERNAL_TEMPERATURE_SENSOR in config:
        sens = await cg.get_variable(config[CONF_EXTERNAL_TEMPERATURE_SENSOR])
        cg.add(var.set_external_temperature_sensor(sens))
