"""Read MeshCore CYD v1 journals from a backup and stream JSON Lines to stdout."""
import argparse
import json
from pathlib import Path
import struct
import sys
from zlib import crc32


FRAME = struct.Struct("<68s40s192s96s40sIIB3x5I10II")
assert FRAME.size == 512


def decode(data):
    if len(data) != FRAME.size:
        raise ValueError("partial sector")
    *fields, checksum = FRAME.unpack(data)
    if crc32(data[:-4]) != checksum:
        raise ValueError("checksum mismatch")
    key, sender, text, meta, name, ts, ident, flags, magic, control, count, unread, read_to = fields[:13]
    if magic != 0x3144434D or control > 1 or not count or max(unread, read_to) > count:
        raise ValueError("invalid checkpoint")
    if not key[0] or any(b"\0" not in field for field in fields[:5]):
        raise ValueError("invalid record string")
    row = dict(zip(("key", "sender", "text", "meta", "name"),
                   (field.split(b"\0", 1)[0].decode("utf-8", errors="replace") for field in fields[:5])))
    row.update(ts=ts, id=ident, flags=flags, sequence=count, checkpoint=bool(control),
               unread=unread, read_to=read_to)
    return row


def recover(path, checkpoints=False):
    """Newest first. Report unread state as of the newest intact checkpoint."""
    last = None
    with path.open("rb") as stream:
        size = stream.seek(0, 2)
        for sector in reversed(range((size + 511) // 512)):
            stream.seek(sector * 512)
            try:
                row = decode(stream.read(512))
                if last is None:
                    last = row.copy()
                if row["key"] != last["key"]:
                    raise ValueError("foreign key")
            except ValueError as exc:
                print(f"{path.name} sector {sector} skipped ({exc})", file=sys.stderr)
                continue
            if row["checkpoint"] and not checkpoints:
                continue
            if row["sequence"] <= last["read_to"]:
                row["flags"] &= ~4
            row["file"] = path.name
            yield row


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="meshcore backup directory or one .mc1 file")
    parser.add_argument("--checkpoints", action="store_true", help="include read and preference changes")
    args = parser.parse_args()
    if args.source.is_file():
        paths = [args.source]
    else:
        paths = (file for sub in ("messages", "contacts", "logs")
                 for file in (args.source / sub).glob("*.mc1"))
    found = False
    for file in paths:
        if not file.is_file() or file.is_symlink():
            continue
        for row in recover(file, args.checkpoints):
            found = True
            print(json.dumps(row, separators=(",", ":")))
    if not found:
        parser.error("no valid records found")


if __name__ == "__main__":
    main()
