"""Event-driven, single-companion adapter. No second connection to the radio."""

import asyncio
from collections import deque
from datetime import timedelta
import logging
import time

try:
    import probatio as vol
except ImportError:  # Home Assistant versions using Voluptuous
    import voluptuous as vol

from homeassistant.components.sensor import PLATFORM_SCHEMA, SensorEntity
from homeassistant.core import callback
from homeassistant.exceptions import HomeAssistantError
from homeassistant.helpers import config_validation as cv, entity_registry as er
from homeassistant.helpers.event import async_track_state_change_event, async_track_time_interval

from .model import (Dedup, PREFIX, channel_key, channel_receipt, chat_entity, command, describe,
                    directory, message, resolve, short, stored_message)

_LOGGER = logging.getLogger(__name__)
PLATFORM_SCHEMA = PLATFORM_SCHEMA.extend({
    vol.Required("node_status"): cv.entity_id,
    vol.Required("companion_name"): vol.All(cv.string, vol.Length(min=1)),
    vol.Optional("tcp", default="binary_sensor.meshcore_cyd_companion_tcp"): cv.entity_id,
    vol.Optional("action_prefix", default="meshcore_cyd"): cv.slug,
    vol.Optional("favorites", default=[]): [cv.string],
})


async def async_setup_platform(hass, config, async_add_entities, discovery_info=None):
    async_add_entities([Sync(config)])


class Sync(SensorEntity):
    """Mirror final messages and public metadata into the CYD using paced API calls."""

    _attr_name = "MeshCore CYD Sync"
    _attr_should_poll = False
    _attr_icon = "mdi:message-processing"
    _unrecorded_attributes = frozenset({"messages", "unread", "packets", "directory"})

    def __init__(self, config):
        self.cfg = config
        self._attr_unique_id = f"meshcore_cyd_{config['action_prefix']}"
        self.entries = {}
        self.seen = Dedup()
        self.requests = deque(maxlen=128)
        self.rows = deque(maxlen=30)
        self.pending = deque(maxlen=30)
        self.receipts = deque(maxlen=32)
        self.deliveries = deque(maxlen=30)
        self.mirrored = deque(maxlen=128)
        self.unread = set()
        self.packets = deque(maxlen=20)
        self.sample = {}
        self.test = None
        self.syncing = False
        self.busy = False
        self.ready = False
        self.epoch = 0
        self.last_request = self.last_packet = 0
        self.last_sync = None
        self.lookup_at = 0
        self.result = ""
        self.result_until = 0

    def _source(self, name):
        return er.async_get(self.hass).async_get(self.cfg[name])

    def _online(self):
        return (self.hass.states.is_state(self.cfg["tcp"], "on")
                and self.hass.states.is_state(self.cfg["node_status"], "online"))

    @property
    def native_value(self):
        return "Online" if self._online() else "Offline"

    @property
    def extra_state_attributes(self):
        return {
            "messages": list(self.rows), "unread": sorted(self.unread),
            "directory": list(self.entries.values())[:60], "entries": len(self.entries),
            "packets": list(self.packets), "antenna": dict(self.test or {}),
            "last_sync": self.last_sync, "result": self.result,
        }

    async def async_added_to_hass(self):
        listen = self.hass.bus.async_listen
        for name in ("meshcore_message", "meshcore_message_send_failed", "meshcore_raw_event",
                     "meshcore_delivery_update",
                     "meshcore_connected", "meshcore_disconnected"):
            self.async_on_remove(listen(name, self._event))
        self.async_on_remove(listen("esphome.meshcore_cyd", self._request))
        self.async_on_remove(async_track_state_change_event(
            self.hass, [self.cfg["tcp"], self.cfg["node_status"]], self._link))
        self.async_on_remove(async_track_time_interval(self.hass, self._tick, timedelta(seconds=30)))

    @callback
    def _link(self, event):
        if not self._online():
            self.epoch += 1
            self.ready = False
            self.entries = {}
        elif not self.ready and not self.syncing:
            self.hass.async_create_background_task(self._refresh(), "CYD directory sync")
        self.async_write_ha_state()

    async def _mesh(self, action, data=None, response=True, context=None):
        node = self._source("node_status")
        if not node or node.platform != "meshcore" or not node.config_entry_id:
            raise HomeAssistantError("MeshCore entry unavailable")
        return await self.hass.services.async_call(
            "meshcore", action, dict(data or {}, entry_id=node.config_entry_id),
            blocking=True, return_response=response, context=context)

    async def _cyd(self, action, data):
        if not self.hass.states.is_state(self.cfg["tcp"], "on"):
            return False
        try:
            await self.hass.services.async_call("esphome", self.cfg["action_prefix"] + "_" + action,
                                                data, blocking=True)
        except (HomeAssistantError, vol.Invalid, TimeoutError):
            _LOGGER.warning("CYD %s action unavailable", action)
            return False
        return True

    async def _tick(self, now):
        if self.test and self.test["active"] and not self._online():
            self._finish_test()
        if not self._online():
            return
        if self.syncing:
            # A large directory can take several minutes. Keep the terminal live.
            await self._radio()
        elif not self.ready:
            await self._refresh()
        else:
            await self._radio()
            await self._replay()
        self.async_write_ha_state()

    async def _replay(self):
        # Only mirror events missed while ESPHome was down. Never replay a send request.
        while self.pending and self._online():
            row, identity = self.pending[0]
            replay = dict(row, status="history") if row["status"] == "rx" else row
            if not await self._cyd("message", replay):
                return
            self.mirrored.append(identity)
            if self.pending and self.pending[0][0] is row:
                self.pending.popleft()
            await asyncio.sleep(0.5)

    async def _history(self, target):
        """A user-initiated read of one conversation. Never send a chat command."""
        node = self._source("node_status")
        target = resolve(target, self.entries)
        entity = chat_entity(self.cfg["node_status"], target)
        if not node or node.platform != "meshcore" or not node.config_entry_id or not entity:
            await self._radio("Check HA node ID and conversation")
            return
        stores = [getattr(getattr(entry, "runtime_data", None), "store", None)
                  for entry in self.hass.config_entries.async_entries("meshcore_chat")]
        if len(stores) != 1 or not callable(getattr(stores[0], "get_messages", None)):
            await self._radio("MeshCore Chat history unavailable")
            return
        epoch = self.epoch
        # Stay within the journal's ten recent event IDs. Never modify Chat's records.
        async with asyncio.timeout(10):
            records = await stores[0].get_messages(entity, limit=8)
            records = [item for item in records[-8:] if isinstance(item, dict)]
            spam = self.hass.data.get("meshcore_chat", {}).get("spam_filter")
            hidden = set()
            if spam is not None and spam.applies_to(entity):
                hidden = await spam.async_hidden_ids(entity, records)
        count = 0
        for record in records:
            if not self._online() or epoch != self.epoch:
                return
            if record.get("id") in hidden:
                continue
            row = stored_message(record, node.config_entry_id, target, self.entries)
            if not row:
                continue
            key = (target, record["timestamp"], row["sender"], row["body"], row["status"])
            if key in self.mirrored or any(key == pending for _, pending in self.pending):
                continue
            if not await self._cyd("message", row):
                return
            self.mirrored.append(key)
            count += 1
            await asyncio.sleep(0.5)
        await self._radio(f"HA history: {count} forwarded")

    async def _refresh(self):
        if self.syncing:
            return
        self.syncing = True
        self.ready = False
        epoch = self.epoch
        try:
            channels = await self._mesh("get_channels")
            contacts = await self._mesh("get_contacts")
            if not channels or not contacts or channels.get("error") or contacts.get("error"):
                return
            entries = directory(contacts["contacts"], channels["channels"])
            if not self._online() or self.epoch != epoch:
                return
            self.entries = entries
            await self._radio()
            await self._replay()
            for record in entries.values():
                if self.epoch != epoch or not self._online() or not await self._cyd("contact", record):
                    return
                await asyncio.sleep(0.5)
            self.last_sync = int(time.time())
            self.ready = True
        except (HomeAssistantError, KeyError, TimeoutError):
            _LOGGER.warning("MeshCore directory unavailable")
        finally:
            self.syncing = False
            self.async_write_ha_state()

    def _reading(self, key):
        entity = self.cfg["node_status"].replace("_node_status_", "_" + key + "_")
        state = self.hass.states.get(entity)
        try:
            return float(state.state) if state else None
        except ValueError:
            return None

    async def _radio(self, result="", packet=False):
        battery = self._reading("battery_percentage")
        info = []
        for label, key in (("MHz", "frequency"), ("BW", "bandwidth"), ("SF", "spreading_factor"),
                           ("TX dBm", "tx_power"), ("RX", "nb_recv"), ("TX", "nb_sent"),
                           ("Noise", "noise_floor"), ("Q", "tx_queue_len"), ("V", "battery_voltage"),
                           ("TX min", "tx_airtime"), ("RX min", "rx_airtime"), ("Errors", "recv_errors"),
                           ("Flood RX", "recv_flood"), ("Flood TX", "sent_flood"),
                           ("Direct RX", "recv_direct"), ("Direct TX", "sent_direct"),
                           ("Uptime min", "uptime"), ("Nodes", "node_count")):
            value = self._reading(key)
            if value is not None:
                info.append(f"{label} {value:g}")
        rssi = self.sample["rssi"] if packet else 0
        snr = self.sample["snr"] if packet else -100.0
        brief = ""
        if packet:
            sample = self.sample
            brief = "RX"
            if isinstance(sample["kind"], int):
                brief += f" type {sample['kind']}"
            if isinstance(sample["hops"], int):
                brief += f" path {sample['hops']}"
        if result:
            self.result = result
            self.result_until = time.monotonic() + 20
        if time.monotonic() < self.result_until:
            info.insert(0, self.result)
        await self._cyd("radio", dict(name=self.cfg["companion_name"],
                                       battery=round(battery) if battery is not None else -1,
                                       rssi=int(rssi), snr=snr, packet=brief,
                                       channel=self.sample["channel"] if packet else "",
                                       info=short(" | ".join(info), 384)))

    def _finish_test(self):
        self.test.update(active=False, seconds=int(time.time()) - self.test["started"])
        self.async_write_ha_state()

    def _packet(self, data):
        if data.get("event_type") != "EventType.RX_LOG_DATA":
            return False
        payload = data.get("payload")
        if not isinstance(payload, dict):
            return False
        rssi, snr = payload.get("rssi"), payload.get("snr")
        if not isinstance(rssi, (float, int)) or not isinstance(snr, (float, int)):
            return False
        decoded = payload.get("decrypted")
        if not isinstance(decoded, dict):
            decoded = {}
        channel = channel_key(decoded.get("channel_idx")) if decoded.get("decrypted") else ""
        if self.test and self.test["active"]:
            t = self.test
            if t["target"] and t["target"] != channel:
                return False
            t["samples"] += 1
            t["min"] = min(t.get("min", rssi), rssi)
            t["max"] = max(t.get("max", rssi), rssi)
            for field, value in (("avg_rssi", rssi), ("avg_snr", snr)):
                t[field] += (value - t[field]) / t["samples"]
        self.sample = dict(stamp=int(time.time()), rssi=rssi, snr=snr, channel=channel,
                           kind=payload.get("payload_type"), hops=payload.get("path_len"))
        self.packets.appendleft(self.sample)
        if time.monotonic() - self.last_packet < 1:
            return False
        self.last_packet = time.monotonic()
        return True

    async def _event(self, event):
        node = self._source("node_status")
        data = event.data
        if not node or not node.config_entry_id or node.config_entry_id != data.get("entry_id"):
            return
        if event.event_type == "meshcore_raw_event":
            if self._packet(data):
                self.async_write_ha_state()
                await self._radio(packet=True)
                return
            receipt = channel_receipt(data, self.entries)
            if not receipt:
                return
            # Let the enriched logbook event win its normal 500 ms collection
            # window. Missing final events still get an independent display path.
            self.receipts.append(receipt)
            await asyncio.sleep(1)
            if receipt not in self.receipts:
                return
            self.receipts.remove(receipt)
            data = receipt
        elif event.event_type == "meshcore_delivery_update":
            if (not data.get("outgoing") or data.get("progressive") or not data.get("send_id")
                    or data.get("message_type") != "channel"):
                return
            update = message(data, self.entries)
            if not update or not update["info"]:
                return
            for send_id, existing in self.deliveries:
                if (send_id == data["send_id"] and existing["target"] == update["target"]
                        and existing["body"] == update["body"]):
                    existing["info"] = update["info"]
                    await self._radio(short(existing["name"] + " | " + update["info"]))
                    self.async_write_ha_state()
                    break
            return
        if event.event_type in ("meshcore_connected", "meshcore_disconnected"):
            self.ready = False
            self.epoch += 1
            self.sample = {}
            self.receipts.clear()
            self.deliveries.clear()
            return
        failed = event.event_type == "meshcore_message_send_failed"
        # HA may drain the companion queue before the startup directory sync.
        # Consult only the HA cache, rate-limited for unknown senders.
        prefix = str(data.get("pubkey_prefix") or "").lower()
        if (data.get("message_type") == "direct" and PREFIX.fullmatch(prefix)
                and resolve(prefix, self.entries) == prefix and time.monotonic() - self.lookup_at > 10):
            self.lookup_at = time.monotonic()
            try:
                contacts = await self._mesh("get_contacts")
                if contacts and not contacts.get("error"):
                    self.entries.update(directory(contacts["contacts"], []))
            except (HomeAssistantError, TimeoutError):
                pass
        row = message(data, self.entries, failed)
        if not row or not row["body"]:
            return
        if event.event_type == "meshcore_message" and row["status"] == "rx":
            for receipt in self.receipts:
                if (receipt["correlation_key"] == data.get("correlation_key")
                        and receipt["channel_idx"] == data.get("channel_idx")
                        and receipt["sender_name"] == data.get("sender_name")
                        and receipt["message"] == data.get("message")):
                    row["stamp"] = receipt["timestamp"]
                    self.receipts.remove(receipt)
                    break
        identity = (row["target"], data.get("timestamp"), row["sender"], row["body"],
                    "history" if row["status"] == "rx" else row["status"])
        if not self.seen.accept(data, row):
            if event.event_type == "meshcore_message":
                self.mirrored.append(identity)
            return
        if data.get("send_id") and row["status"] == "sent":
            self.deliveries.append((data["send_id"], row))
        self.rows.appendleft(row)
        if row["status"] == "rx":
            self.unread.add(row["target"])
            direct = data.get("message_type") == "direct"
            mention = self.cfg["companion_name"].casefold() in row["body"].casefold()
            favorite = direct and row["target"] in self.cfg["favorites"]
            if direct or mention or favorite:
                self.hass.bus.async_fire("meshcore_cyd_alert", {
                    "direct": direct, "mention": mention, "favorite": favorite,
                    "sender": row["sender"], "target": row["target"]})
        self.async_write_ha_state()
        if identity in self.mirrored:
            return
        if await self._cyd("message", row):
            self.mirrored.append(identity)
        elif not failed:
            self.pending.append((row, identity))

    async def _request(self, event):
        tcp = self._source("tcp")
        if (event.context.user_id or not tcp or tcp.platform != "esphome" or not tcp.device_id
                or tcp.device_id != event.data.get("device_id")):
            return
        if event.context.id in self.requests:
            return
        self.requests.append(event.context.id)
        op, target, body = (str(event.data.get(k, "")) for k in ("op", "target", "body"))
        if op == "read":
            if target:
                self.unread.discard(target)
            else:
                self.unread.clear()
            self.async_write_ha_state()
            return
        if op == "antenna_stop" and self.test:
            self._finish_test()
            return
        if not self._online():
            await self._radio("Offline. No command sent.")
            return
        if op == "antenna_start":
            if target and (target not in self.entries or self.entries[target]["kind"] != "channel"):
                await self._radio("Unknown antenna channel")
                return
            self.test = dict(started=int(time.time()), active=True, samples=0, avg_rssi=0.0, avg_snr=0.0,
                             target=target)
            self.async_write_ha_state()
            return
        if op == "refresh":
            await self._refresh()
            return
        if op == "stats":
            self.result_until = 0
            await self._radio()
            return
        if self.busy or time.monotonic() - self.last_request < 1:
            await self._radio("Busy. No command sent.")
            return
        self.busy = True
        try:
            if op == "history":
                self.last_request = time.monotonic()
                try:
                    await self._history(target)
                except (AttributeError, KeyError, TypeError, OSError, ValueError, TimeoutError, HomeAssistantError):
                    await self._radio("MeshCore Chat history unavailable")
                return
            try:
                action, args, response = command(op, target, body, self.entries, self.cfg["companion_name"])
            except ValueError as exc:
                # Only the validation layer raises public, fixed-text messages.
                await self._radio(str(exc))
                if op == "send" and target in self.entries:
                    await self._cyd("message", dict(target=target, name=self.entries[target]["name"],
                                                   sender="Me", body="Not sent. " + str(exc),
                                                   stamp=int(time.time()), status="failed", info=""))
                return
            self.last_request = time.monotonic()
            result = await self._mesh(action, args, response, event.context)
            if response:
                await self._radio(describe(op, result))
        except (HomeAssistantError, vol.Invalid, TimeoutError, ValueError):
            await self._radio("No result. Check HA before retrying.")
        finally:
            self.busy = False
            self.async_write_ha_state()
