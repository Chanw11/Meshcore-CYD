"""Host-only HA event simulations using real YAML and adapter code, no radio."""


import importlib
import json
from pathlib import Path
import sys
from types import ModuleType, SimpleNamespace
import unittest
from unittest.mock import AsyncMock, Mock, patch

import jinja2
import voluptuous as vol
import yaml

ROOT = Path(__file__).resolve().parents[1]
HA = ROOT / "home_assistant"
sys.path.insert(0, str(HA / "custom_components"))
from meshcore_cyd import model

KEY = "c0123456789abcde" * 4
CONTACT = dict(public_key=KEY, adv_name="Alice", type=1, added_to_node=True, secret="DO_NOT_COPY")
CHANNEL = dict(channel_idx=0, channel_name="Public", channel_secret="DO_NOT_COPY")
ENTRIES = model.directory([CONTACT], [CHANNEL])
EVENT = dict(entry_id="radio", sender_name="Alice", message_type="direct", message="Hi",
             pubkey_prefix=KEY[:12], timestamp="2026-10-03T18:08:47.722+00:00", hop_count=0, snr=0)


def load_adapter():
    # Minimal HA registration surface. Real adapter callbacks and service arguments execute below.
    modules = {}

    def stub(name, **fields):
        mod = ModuleType("homeassistant." + name)
        vars(mod).update(fields)
        modules[mod.__name__] = mod

    modules["homeassistant"] = ModuleType("homeassistant")
    stub("components")
    stub("components.sensor", PLATFORM_SCHEMA=vol.Schema({"platform": str}), SensorEntity=object)
    stub("core", callback=lambda f: f)
    stub("exceptions", HomeAssistantError=RuntimeError)
    stub("helpers", config_validation=SimpleNamespace(string=str, slug=str, entity_id=str),
         entity_registry=SimpleNamespace(async_get=lambda hass: SimpleNamespace(async_get=hass.registry.get)))
    stub("helpers.event", async_track_state_change_event=Mock(), async_track_time_interval=Mock())
    with patch.dict(sys.modules, modules):
        return importlib.import_module("meshcore_cyd.sensor")


adapter = load_adapter()
PACKAGE = yaml.safe_load((HA / "packages/meshcore_cyd.yaml").read_text(encoding="utf-8"))
ACTIONS = {a["action"]: a["variables"] for a in yaml.safe_load(
    (ROOT / "packages/controller.yaml").read_text(encoding="utf-8"))["api"]["actions"]}


def event(name="meshcore_message", **data):
    return SimpleNamespace(event_type=name, data=data, context=SimpleNamespace(user_id=None, id=object()))


class PublicData(unittest.TestCase):
    def test_privacy_and_identity(self):
        self.assertNotIn("DO_NOT_COPY", str(ENTRIES))
        self.assertEqual(model.message(EVENT, ENTRIES)["target"], KEY)
        self.assertEqual(model.message(EVENT, {})["target"], KEY[:12])
        duplicate = dict(CONTACT, public_key=KEY[:12] + "0" * 52)
        collision = model.directory([CONTACT, duplicate], [])
        with self.assertRaises(ValueError):
            model.command("send", KEY[:12], "ambiguous", collision, "T096")
        discovered = model.directory([dict(CONTACT, added_to_node=False)], [])
        with self.assertRaises(ValueError):
            model.command("send", KEY, "unknown", discovered, "T096")

    def test_commands_and_byte_limits(self):
        action, args, _ = model.command("send", "c0", "é" * 77, ENTRIES, "T096")
        self.assertEqual(action, "send_channel_message")
        self.assertFalse(args["truncate"])
        for target, bad in (("c0", "é" * 78), (KEY, "😀" * 41), (KEY, "x\0y"), ("c00", "x")):
            with self.assertRaises(ValueError):
                model.command("send", target, bad, ENTRIES, "T096")
        self.assertEqual(model.command("send", KEY, "😀" * 40, ENTRIES, "T096")[1]["max_attempts"], 1)
        for op in ("set_channel", "get_msg", "reboot", "set_radio", "execute_command", "reset_path"):
            with self.assertRaises(ValueError):
                model.command(op, KEY, "anything", ENTRIES, "T096")
        for op in ("advert", "flood", "trace", "telemetry", "status", "path"):
            self.assertNotIn("anything", str(model.command(op, KEY, "anything", ENTRIES, "T096")))
        self.assertEqual(model.short("a" * 38 + "é", 39), "a" * 38)

    def test_delivery(self):
        sent = dict(EVENT, outgoing=True, ack_received=False)
        self.assertEqual(model.message(sent, ENTRIES)["status"], "sent")
        self.assertEqual(model.message(dict(sent, ack_received=True), ENTRIES)["status"], "ack")
        channel = dict(EVENT, message_type="channel", channel_idx=0, correlation_key="0:1234",
                       rx_log_data=[dict(path="ff", rssi=-80, secret="hidden")])
        row = model.message(channel, ENTRIES)
        self.assertIn("RSSI -80", row["info"])
        self.assertNotIn("hidden", str(row))
        dedup = model.Dedup()
        self.assertTrue(dedup.accept(channel, row))
        self.assertFalse(dedup.accept(dict(channel, timestamp=1), row))
        self.assertTrue(dedup.accept(channel, dict(row, body="Other")))
        failure = dict(message_type="direct", target=f"public key '{KEY}'", reason="rejected")
        self.assertEqual(model.message(failure, ENTRIES, True)["status"], "failed")

    def test_configuration(self):
        manifest = json.loads((HA / "custom_components/meshcore_cyd/manifest.json").read_text())
        self.assertEqual(manifest["domain"], PACKAGE["sensor"][0]["platform"])
        env = jinja2.Environment()

        def templates(value):
            if isinstance(value, list):
                for item in value:
                    templates(item)
            if isinstance(value, dict):
                for item in value.values():
                    templates(item)
            if isinstance(value, str) and ("{{" in value or "{%" in value):
                env.parse(value)

        for path in HA.rglob("*.yaml"):
            templates(yaml.safe_load(path.read_text(encoding="utf-8")))


class SyncFlow(unittest.IsolatedAsyncioTestCase):
    def setUp(self):
        cfg = adapter.PLATFORM_SCHEMA(PACKAGE["sensor"][0])
        self.sync = adapter.Sync(cfg)
        self.sync.entries = ENTRIES
        self.sync.async_write_ha_state = Mock()
        self.calls = []
        self.online = True

        async def service(domain, action, data, **kwargs):
            self.calls.append((domain, action, data))
            if domain == "esphome":
                self.assertEqual(ACTIONS[action.removeprefix("meshcore_cyd_")].keys(), data.keys())
            else:
                self.assertEqual(data["entry_id"], "radio")
                return {"get_contacts": {"contacts": [CONTACT]}, "get_channels": {"channels": [CHANNEL]}}.get(action)

        self.sync.hass = SimpleNamespace(
            registry={cfg["node_status"]: SimpleNamespace(platform="meshcore", config_entry_id="radio"),
                      cfg["tcp"]: SimpleNamespace(platform="esphome", device_id="cyd")},
            states=SimpleNamespace(is_state=lambda *args: self.online, get=lambda *args: None),
            services=SimpleNamespace(async_call=service), bus=SimpleNamespace(async_fire=Mock()))

    async def test_rx_duplicate_other_entry_read(self):
        await self.sync._event(event(**dict(EVENT, entry_id="other")))
        self.assertEqual(self.calls, [])
        for _ in range(2):
            await self.sync._event(event(**EVENT))
        self.assertEqual(len(self.calls), 1)
        self.assertEqual(self.sync.unread, {KEY})
        self.sync.hass.bus.async_fire.assert_called_once()
        await self.sync._request(event("esphome.meshcore_cyd", op="read", target=KEY, device_id="cyd"))
        self.assertFalse(self.sync.unread)

    async def test_offline_replay_and_no_send_queue(self):
        self.online = False
        await self.sync._event(event(**EVENT))
        request = event("esphome.meshcore_cyd", device_id="cyd", op="send", target=KEY, body="hi")
        await self.sync._request(request)
        self.assertEqual(self.calls, [])
        self.online = True
        with patch.object(adapter.asyncio, "sleep", AsyncMock()):
            await self.sync._refresh()
        self.assertTrue(self.sync.ready)
        self.assertEqual([d["status"] for _, a, d in self.calls if a.endswith("_message")], ["history"])
        self.assertFalse(any(a.startswith("send") for _, a, _ in self.calls))
        self.assertFalse(self.sync.pending)

    async def test_request_guard(self):
        request = event("esphome.meshcore_cyd", device_id="wrong", op="send", target=KEY, body="reboot")
        await self.sync._request(request)
        self.assertFalse(self.calls)
        request.data["device_id"] = "cyd"
        await self.sync._request(request)
        self.sync.last_request = 0
        await self.sync._request(request)
        self.assertEqual([a for d, a, _ in self.calls if d == "meshcore"], ["send_message"])
        self.assertEqual(self.calls[0][2]["message"], "reboot")

    async def test_heartbeat_during_directory_sync(self):
        self.sync.syncing = True
        await self.sync._tick(None)
        self.assertEqual([c[1] for c in self.calls], ["meshcore_cyd_radio"])
        self.assertEqual(self.calls[0][2]["packet"], "")

    async def test_channel_antenna_and_redaction(self):
        await self.sync._request(event("esphome.meshcore_cyd", device_id="cyd", op="antenna_start", target="c0"))
        for slot in (1, 0):
            await self.sync._event(event("meshcore_raw_event", entry_id="radio", event_type="EventType.RX_LOG_DATA",
                                         payload=dict(rssi=-86, snr=2, payload_type=5, path_len=1,
                                                      decrypted=dict(decrypted=True, channel_idx=slot,
                                                                     secret="sensitive"))))
        self.assertEqual(self.sync.test["samples"], 1)
        self.assertEqual(self.calls[-1][2]["channel"], "c0")
        self.assertEqual(self.calls[-1][2]["packet"], "RX type 5 path 1")
        self.assertNotIn("sensitive", str(self.calls))

    async def test_antenna_and_heartbeat(self):
        await self.sync._request(event("esphome.meshcore_cyd", device_id="cyd", op="antenna_start"))
        for rssi in (-40, -60):
            await self.sync._event(event("meshcore_raw_event", entry_id="radio", event_type="EventType.RX_LOG_DATA",
                                         payload=dict(rssi=rssi, snr=0.0, secret="hidden")))
        await self.sync._radio()
        self.assertEqual(self.calls[-1][2]["rssi"], 0)
        self.assertEqual(self.sync.test["samples"], 2)
        self.assertEqual(self.sync.test["avg_rssi"], -50)
        self.assertNotIn("hidden", str(self.sync.extra_state_attributes))


if __name__ == "__main__":
    unittest.main()
