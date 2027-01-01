"""Local companion radio transport derived from matthew73210/meshcore-ble-bridge (MIT)."""

import esphome.codegen as cg
from esphome.components import ble_client, esp32_ble_tracker, socket
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_PORT

DEPENDENCIES = ["ble_client", "wifi"]
AUTO_LOAD = ["socket"]
DOMAIN = "meshcore_ble_bridge"
MeshCoreBLEBridge = cg.esphome_ns.namespace(DOMAIN).class_(
    "MeshCoreBLEBridge", cg.Component, ble_client.BLEClientNode
)


def single_host(value):
    net = cv.ipv4network(value)
    addr = net.network_address
    if net.prefixlen != 32 or addr.is_unspecified or addr.is_multicast or addr.is_reserved:
        raise cv.Invalid("Provide one fixed Home Assistant unicast IPv4 address")
    return net


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(MeshCoreBLEBridge),
            cv.Required("default_pin"): cv.int_range(min=-1, max=999999),
            cv.Required("allowed_client"): single_host,
            cv.Optional(CONF_PORT, default=5000): cv.port,
            cv.Optional("reconnect_seconds", default=3): cv.int_range(min=1, max=60),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    .extend(esp32_ble_tracker.ESP_BLE_DEVICE_SCHEMA)
    .extend(ble_client.BLE_CLIENT_SCHEMA),
    socket.consume_sockets(1, DOMAIN, socket.SocketType.TCP_LISTEN),
    socket.consume_sockets(1, DOMAIN),
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    socket.require_tcp_listener()
    socket.add_ipv4_allow(var.set_allow, [config["allowed_client"]], config[CONF_ID])
    cg.add(var.set_default_pin(config["default_pin"]))
    cg.add(var.set_port(config[CONF_PORT]))
    cg.add(var.set_backoff(config["reconnect_seconds"] * 1000))
    await ble_client.register_ble_node(var, config)
    await esp32_ble_tracker.register_ble_device(
        cg.RawExpression("&meshcore_ble_bridge::discovery"), config
    )
    await cg.register_component(var, config)
