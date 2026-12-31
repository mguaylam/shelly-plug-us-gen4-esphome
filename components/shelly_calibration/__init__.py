"""Apply the per-unit Shelly meter calibration kept by the conversion firmware."""
import esphome.codegen as cg
from esphome.components.esp32 import include_builtin_idf_component
import esphome.config_validation as cv
from esphome.const import CONF_ID

DEPENDENCIES = ["esp32"]
CONF_BL0942_ID = "bl0942_id"

ns = cg.esphome_ns.namespace("shelly_calibration")
ShellyCalibration = ns.class_("ShellyCalibration", cg.Component)
BL0942 = cg.esphome_ns.namespace("bl0942").class_("BL0942", cg.PollingComponent)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(ShellyCalibration),
        cv.Required(CONF_BL0942_ID): cv.use_id(BL0942),
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    include_builtin_idf_component("nvs_flash")
    var = cg.new_Pvariable(config[CONF_ID], await cg.get_variable(config[CONF_BL0942_ID]))
    await cg.register_component(var, config)
