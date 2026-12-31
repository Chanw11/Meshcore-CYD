"""Only these public fields may cross the adapter. No raw commands or event dumps."""

from collections import deque
from datetime import datetime
from hashlib import sha256
import re
import time

KEY = re.compile(r"[0-9a-f]{64}")
PREFIX = re.compile(r"[0-9a-f]{12}")
CHANNEL = re.compile(r"c(0|[1-9]\d{0,2})")
KINDS = {1: "companion", 2: "repeater", 3: "room", 4: "sensor"}


def short(value, limit=95):
    """Trim at byte boundaries for the fixed-size archive records."""
    return str(value or "").replace("\0", "").encode()[:limit].decode(errors="ignore")


def channel_key(index):
    if type(index) is int and 0 <= index <= 255:
        return f"c{index}"
    return ""


def directory(contacts, channels):
    """Project cached MeshCore-HA service responses into public contact records."""
    result = {}
    for item in channels:
        target = channel_key(item.get("channel_idx"))
        if target:
            result[target] = dict(target=target, name=short(item.get("channel_name") or target, 39),
                                  kind="channel", info=f"Slot {target[1:]}")
    for item in sorted(contacts, key=lambda c: (bool(c.get("added_to_node")), c.get("last_advert") or 0),
                       reverse=True):
        target = str(item.get("public_key")).lower()
        if not KEY.fullmatch(target):
            continue
        hops = item.get("out_path_len")
        route = "Unknown"
        if hops == -1:
            route = "Flood"
        elif hops == 0:
            route = "Direct"
        elif isinstance(hops, int) and hops > 0:
            route = f"{hops} hops {short(item.get('out_path'), 24)}"
        fields = [] if item.get("added_to_node") else ["Discovered"]
        if item.get("last_advert"):
            fields.append(f"Adv {item['last_advert']}")
        fields.append(route)
        lat, lon = item.get("adv_lat"), item.get("adv_lon")
        if lat is not None and lon is not None and (lat or lon):
            fields.append(f"{lat},{lon}")
        result[target] = dict(target=target, name=short(item.get("adv_name") or target[:12], 39),
                              kind=KINDS.get(item.get("type"), "unknown"), info=short(" | ".join(fields)))
    return result


def resolve(target, entries):
    if PREFIX.fullmatch(target):
        matches = [key for key in entries if key.startswith(target)]
        if len(matches) == 1:
            return matches[0]
    return target


def destination(event, entries):
    if event.get("message_type") == "channel":
        return channel_key(event.get("channel_idx"))
    if event.get("message_type") == "direct":
        target = str(event.get("pubkey_prefix") or "").lower()
        failure = re.fullmatch(r"public key '([a-f0-9]+)'", str(event.get("target")))
        if failure:
            target = failure[1]
        if PREFIX.fullmatch(target) or KEY.fullmatch(target):
            return resolve(target, entries)
    return ""


def channel_receipt(data, entries):
    """Use decoded queue events only, never promiscuous RX_LOG packet contents."""
    if data.get("event_type") != "EventType.CHANNEL_MSG_RECV":
        return None
    payload = data.get("payload")
    if not isinstance(payload, dict):
        return None
    idx, stamp, text = (payload.get(k) for k in ("channel_idx", "sender_timestamp", "text"))
    target = channel_key(idx)
    if (not target or type(stamp) is not int or not 0 < stamp <= 2147483647
            or not isinstance(text, str) or not text):
        return None
    name, sep, body = text.partition(": ")
    if not sep or not name.strip():
        name, body = "Unknown", text
    hops = payload.get("path_len")
    # MeshCore HA 3.0.11 uses the same key on the final channel event.
    key = sha256(f"{idx}:{stamp}".encode()).hexdigest()[:16]
    return dict(message_type="channel", channel_idx=idx, timestamp=stamp, correlation_key=key,
                channel=entries.get(target, {}).get("name", "Public" if idx == 0 else target),
                sender_name=name.strip(), message=body.strip(), snr=payload.get("SNR"),
                hop_count=hops if type(hops) is int and 0 <= hops < 255 else 0)


def chat_entity(node_status, target):
    """Reconstruct the upstream logbook identifier without a free-form entity selector."""
    match = re.fullmatch(r"sensor[.]meshcore_([0-9a-f]{6})_node_status_\w+", node_status)
    if not match:
        return None
    if CHANNEL.fullmatch(target):
        suffix = "ch_" + target[1:]
    elif KEY.fullmatch(target) or PREFIX.fullmatch(target):
        suffix = target[:6]
    else:
        return None
    return f"binary_sensor.meshcore_{match[1]}_{suffix}_messages"


def stored_message(record, entry_id, target, entries):
    """Project Chat records through the same allowlist and identity checks as live events."""
    if (not entry_id or record.get("entry_id") != entry_id or record.get("hidden")
            or not isinstance(record.get("text"), str) or not record["text"]
            or not record.get("timestamp") or destination(record, entries) != target):
        return None
    event = dict(record, sender_name=record.get("sender"), message=record["text"])
    try:
        row = message(event, entries)
    except (ValueError, TypeError, OverflowError, OSError):
        return None
    if not row or not 0 < row["stamp"] <= 2147483647 or not row["body"]:
        return None
    if row["status"] == "rx":
        row["status"] = "history"
    return row


def message(event, entries, failed=False):
    """A single final meshcore_message is canonical, never a progressive send."""
    target = destination(event, entries)
    if not target:
        return None
    raw = event.get("timestamp")
    stamp = int(datetime.fromisoformat(raw).timestamp()) if isinstance(raw, str) else int(raw or time.time())
    outgoing = bool(event.get("outgoing") or failed)
    name = event.get("channel") or event.get("receiver_name" if outgoing else "sender_name")
    name = entries.get(target, {}).get("name") or name or target[:12]
    sender = "Me" if outgoing else event.get("author") or event.get("sender_name") or target[:12]
    info = []
    status = "rx"
    if failed:
        status = "failed"
    elif outgoing:
        status = "ack" if event.get("ack_received") and event.get("message_type") == "direct" else "sent"
        if event.get("message_type") == "direct":
            if event.get("ack_received") is False:
                info.append("No ACK heard")
            if type(event.get("attempts")) is int:
                info.append(f"Attempts {event['attempts']}")
        elif event.get("repeats_observable") is False:
            info.append("Repeats not observable")
        elif type(event.get("repeater_count")) is int:
            info.append(f"Copies heard {event['repeater_count']}")
    else:
        copies = [c for c in event.get("rx_log_data") or [] if isinstance(c, dict)]
        first = copies[0] if copies else {}
        for label, value in (("RSSI", first.get("rssi")), ("SNR", event.get("snr", first.get("snr"))),
                             ("Hops", event.get("hop_count")), ("Copies", len(copies) or None),
                             ("Route", first.get("route_typename")), ("Path", first.get("path") or None)):
            if value is not None:
                info.append(f"{label} {value}")
    body = f"Send failed ({event.get('reason', 'unknown')})" if failed else event.get("message")
    return dict(target=target, name=short(name, 39), sender=short(sender, 39), body=short(body, 191),
                stamp=stamp, status=status, info=short(" | ".join(info)))


class Dedup:
    """Replay window for HA events, including channel copies with sender time."""

    def __init__(self):
        self.seen = deque(maxlen=256)

    def accept(self, event, row):
        tag = event.get("send_id") or event.get("correlation_key") or event.get("timestamp")
        key = (tag, row["target"], row["sender"], row["body"], row["status"])
        if key in self.seen:
            return False
        self.seen.append(key)
        return True


def command(op, target, body, entries, name):
    """Return an allowed service, arguments and response requirement, or refuse."""
    if op in ("advert", "flood"):
        return "execute_command", {"command": "send_advert " + ("true" if op == "flood" else "false")}, True
    target = resolve(target, entries)
    if target not in entries or entries[target]["info"].startswith("Discovered"):
        raise ValueError("Unknown or unadded contact")
    if op == "send":
        if not body.strip() or "\0" in body:
            raise ValueError("Invalid text")
        if CHANNEL.fullmatch(target):
            if len(body.encode()) > 158 - len(name.encode()):
                raise ValueError("Channel text too long")
            return "send_channel_message", {"channel_idx": int(target[1:]), "message": body, "truncate": False}, False
    if not KEY.fullmatch(target):
        raise ValueError("Full key required")
    if op == "send":
        if len(body.encode()) > 160:
            raise ValueError("Direct text too long")
        return "send_message", {"pubkey_prefix": target, "message": body, "max_attempts": 1,
                                "flood_fallback": False}, False
    if op == "trace":
        return "trace", {"pubkey_prefix": target}, True
    verb = {"telemetry": "req_telemetry_sync", "status": "req_status_sync",
            "path": "send_path_discovery_sync"}.get(op)
    if not verb:
        raise ValueError("Unsupported operation")
    return "execute_command", {"command": f"{verb} {target}"}, True


def describe(op, result):
    """Allowlist the fields displayed for command responses."""
    if not result or result.get("error"):
        return f"{op} unsuccessful"
    trace = result.get("trace") or {}
    if trace:
        path = " > ".join(str(p["hash"]) for p in trace.get("path", []) if p.get("hash"))
        return short(f"{trace.get('round_trip_ms')}ms {trace.get('hops')} hops {path}")
    fields = [f"{k} {result[k]}" for k in ("bat", "battery_mv", "last_rssi", "last_snr", "uptime",
                                          "noise_floor", "out_path", "path", "path_len") if k in result]
    for sample in result.get("lpp") or []:
        if isinstance(sample, dict) and isinstance(sample.get("value"), (int, float)):
            fields.append(f"{sample.get('type')} {sample['value']}")
    return short(" | ".join(fields) or f"{op} response received")
