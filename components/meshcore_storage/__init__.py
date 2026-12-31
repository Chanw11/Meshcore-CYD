"""MeshCore asynchronous archive on a dedicated SPI3 bus."""
import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import esp32
from esphome.const import CONF_ID

DEPENDENCIES = ["esp32"]
Storage = cg.esphome_ns.namespace("meshcore_storage").class_("Storage", cg.Component)
CONFIG_SCHEMA = cv.Schema({
    cv.GenerateID(): cv.declare_id(Storage),
    cv.Optional("clk", default=18): cv.int_range(min=0, max=33),
    cv.Optional("mosi", default=23): cv.int_range(min=0, max=33),
    cv.Optional("miso", default=19): cv.int_range(min=0, max=39),
    cv.Optional("cs", default=5): cv.int_range(min=0, max=33),
    cv.Optional("reserve_mb", default=64): cv.int_range(min=1, max=4096),
    cv.Optional("channel_days", default=365): cv.int_range(min=0, max=65535),
    cv.Optional("statistics_days", default=90): cv.int_range(min=0, max=65535),
    cv.Optional("diagnostic_days", default=7): cv.int_range(min=0, max=65535),
}).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    esp32.require_fatfs()
    esp32.require_vfs_dir()
    for dependency in ("esp_driver_sdspi", "esp_driver_sdmmc", "sdmmc", "wear_levelling"):
        esp32.include_builtin_idf_component(dependency)
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.configure(*(config[k] for k in
                           ("clk", "mosi", "miso", "cs", "reserve_mb", "channel_days",
                            "statistics_days", "diagnostic_days"))))
