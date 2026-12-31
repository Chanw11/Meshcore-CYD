"""Assemble pasteable ESPHome YAML and a local component ZIP without reading local credentials."""
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED
import re
import shutil
import base64
import secrets
import sys

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / ".local" / "device-builder"
OUT.mkdir(parents=True, exist_ok=True)
blocks = {}


def merge(text):
    key = None
    for line in text.splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        if not line.startswith(" "):
            if not line.endswith(":"):
                raise ValueError(line)
            key = line[:-1]
            blocks.setdefault(key, [])
        elif key != "packages":
            blocks[key].append(line)


def assemble(path):
    source = path.read_text(encoding="utf-8")
    merge(source)
    for package in re.findall(r"!include (\S+)", source):
        assemble(path.parent / package)


assemble(ROOT / "meshcore-cyd.yaml")
del blocks["packages"]
yaml = "\n".join(key + ":\n" + "\n".join(body) + "\n" for key, body in blocks.items())
yaml = yaml.replace("path: components", "path: meshcore_local/components")
local = OUT / "meshcore_local"
local.mkdir(exist_ok=True)
with ZipFile(OUT / "meshcore-local.zip", "w", ZIP_DEFLATED) as archive:
    for src in [ROOT / "partitions.csv", *sorted((ROOT / "components").glob("meshcore_*/*"))]:
        if src.name not in ("LICENSE", "partitions.csv") and src.suffix not in (".py", ".h", ".cpp"):
            continue
        dest = local / src.relative_to(ROOT)
        dest.parent.mkdir(exist_ok=True, parents=True)
        shutil.copyfile(src, dest)
        archive.write(dest, dest.relative_to(OUT).as_posix())
(OUT / "meshcore-cyd.yaml").write_text(yaml, encoding="utf-8")
if "--test" in sys.argv:
    for key in ("esp32_ble", "wifi"):
        assert yaml.count("\n" + key + ":\n") == 1
        yaml = yaml.replace("\n" + key + ":\n", "\n" + key + ":\n  enable_on_boot: false\n")
    assert "startup_page: Chats" in yaml
    yaml = yaml.replace("startup_page: Chats", "startup_page: Hardware")
    (OUT / "hardware-check.yaml").write_text(yaml, encoding="utf-8")
    example = (ROOT / "secrets.example.yaml").read_text(encoding="utf-8")
    key = base64.b64encode(secrets.token_bytes(32)).decode()
    (OUT / "secrets.yaml").write_text(re.sub(r"(?m)^api_key: .*", f'api_key: "{key}"', example), encoding="utf-8")
