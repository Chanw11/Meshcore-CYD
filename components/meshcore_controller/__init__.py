"""LVGL terminal and local alert arbitration."""
from pathlib import Path

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import esp32
from esphome.components.lvgl import defines
from esphome.const import CONF_ID

DEPENDENCIES = ["api", "lvgl", "meshcore_storage", "meshcore_ble_bridge"]
Controller = cg.esphome_ns.namespace("meshcore_controller").class_("Controller", cg.Component)


def select_widgets(config):
    defines.get_lv_fonts_used().update(("montserrat_12", "montserrat_16"))
    defines.add_lv_use("BUTTON", "KEYBOARD", "BUTTONMATRIX", "TEXTAREA", "LABEL")
    return config


CONFIG_SCHEMA = cv.All(
    cv.Schema({
        cv.GenerateID(): cv.declare_id(Controller),
        cv.Optional("bundled_partitions", default=True): cv.boolean,
        cv.Optional("startup_page", default="Chats"): cv.one_of("Chats", "Contacts", "Mesh", "Stats", "Settings", "Hardware"),
        cv.Optional("pulses", default=[3,2,3,3,3]): cv.All(cv.ensure_list(cv.int_range(min=1,max=8)), cv.Length(min=5,max=5)),
        cv.Optional("direct", default=0xA336FF): cv.int_range(min=0, max=0xFFFFFF),
        cv.Optional("channel", default=0x00FF55): cv.int_range(min=0, max=0xFFFFFF),
        cv.Optional("mention", default=0x00FFFF): cv.int_range(min=0, max=0xFFFFFF),
        cv.Optional("favorite", default=0x0060FF): cv.int_range(min=0, max=0xFFFFFF),
        cv.Optional("replies", default=["Received", "Testing", "Yes", "No", "On my way", "Signal report?", "Thank you"]):
            cv.All(cv.ensure_list(cv.string_strict), cv.Length(min=1, max=12)),
    }).extend(cv.COMPONENT_SCHEMA),
    select_widgets,
)


async def to_code(config):
    if config["bundled_partitions"]:
        esp32.add_extra_build_file("partitions.csv", Path(__file__).resolve().parents[2] / "partitions.csv")
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.startup(["Chats", "Contacts", "Mesh", "Stats", "Settings", "Hardware"].index(config["startup_page"])))
    cg.add(var.patterns(*config["pulses"]))
    cg.add(var.colors(*(config[k] for k in ("direct", "channel", "mention", "favorite"))))
    for reply in config["replies"]:
        cg.add(var.reply(reply))
