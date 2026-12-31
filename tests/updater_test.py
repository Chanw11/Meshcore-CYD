"""Regression checks for the updater's private-config and Device Builder contracts."""

import asyncio
import re
import importlib.util
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location(
    "cyd_builder", ROOT / "home_assistant/custom_components/meshcore_cyd_updater/builder.py"
)
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)

DEVICE = "meshcore-cyd.yaml"
OLD = "v0.1.0-alpha.7"
NEW = "v0.1.0-alpha.8"
CONFIG = """esphome:
  name: meshcore-cyd
api:
  encryption:
    key: "private API value"
wifi:
  password: !secret wifi_password
  ap:
    password: "private fallback password"
""" + re.sub(
    r"(?m)^(  meshcore_cyd_release: )v\S+$", r"\g<1>" + OLD,
    (ROOT / "device-builder-add-on.yaml").read_text(encoding="utf-8"),
)
CONFIG = CONFIG.replace(f": {OLD}", f": '{OLD}' # pinned release")


class Socket:
    def __init__(self, config=CONFIG):
        self.config = config
        self.jobs = []
        self.requests = []
        self.conflict = False
        self.changed = False
        self.responses = asyncio.Queue()

    async def send_json(self, request):
        self.requests.append(request)
        command, args = request["command"], request["args"]
        response = {"message_id": request["message_id"]}
        if command == "firmware/get_jobs":
            response["result"] = self.jobs
        elif command == "devices/get_config":
            response["result"] = self.config
        elif command == "devices/update_config":
            assert args["expected"] == self.config
            if self.conflict:
                response.update(error_code="precondition_failed", details="private YAML diff")
            else:
                self.config = args["content"]
                if self.changed:
                    self.config += "# concurrent edit\n"
                response["result"] = None
        elif command == "firmware/install":
            assert args == {"configuration": DEVICE, "port": "OTA"}
            response["result"] = {"job_id": "compile"}
        else:
            raise AssertionError(command)
        await self.responses.put({"event": "unrelated"})
        await self.responses.put(response)

    async def receive_json(self):
        return await self.responses.get()


class ConfigTests(unittest.TestCase):
    def test_patch_preserves_literal_credentials_comments_and_tags(self):
        edited = module.replace_release(CONFIG, NEW)
        self.assertEqual(edited, CONFIG.replace(f"'{OLD}'", f"'{NEW}'", 1))
        self.assertEqual(module.replace_release(edited, NEW), edited)

    def test_reject_ambiguous_unsafe_or_wrong_source(self):
        for invalid in [
            CONFIG + "\nsubstitutions: {}\n",
            CONFIG.replace(module.REF, OLD),
            CONFIG.replace("Chanw11/Meshcore-CYD", "someone/other"),
            CONFIG.replace("[firmware.yaml]", "[different.yaml]"),
        ]:
            with self.assertRaises(module.UpdateError):
                module.replace_release(invalid, NEW)
        with self.assertRaises(module.UpdateError):
            module.replace_release(CONFIG, "main\napi: {}")


class DeviceBuilderTests(unittest.IsolatedAsyncioTestCase):
    async def test_queue_and_confirm_release(self):
        socket = Socket()
        builder = module.Builder(socket)
        self.assertEqual(await builder.queue_install(DEVICE, NEW), "compile")
        self.assertEqual(socket.config, CONFIG.replace(f"'{OLD}'", f"'{NEW}'", 1))
        await builder.confirm_install(DEVICE, "compile", lambda: NEW[1:], NEW[1:])

    async def test_busy_and_concurrent_edit_never_queue_ota(self):
        for case in ("busy", "conflict", "changed"):
            with self.subTest(case=case):
                socket = Socket()
                socket.conflict = case == "conflict"
                socket.changed = case == "changed"
                if case == "busy":
                    socket.jobs = [{"configuration": DEVICE, "status": "queued"}]
                with self.assertRaises(module.UpdateError) as error:
                    await module.Builder(socket).queue_install(DEVICE, NEW)
                self.assertNotIn("private", str(error.exception))
                self.assertNotIn("firmware/install", [r["command"] for r in socket.requests])

    async def test_compile_failure_or_ota_failure_is_reported(self):
        for association in ("job_id", "depends_on"):
            socket = Socket()
            socket.jobs = [{"configuration": DEVICE, association: "compile", "status": "failed",
                            "output": "private build output"}]
            with self.assertRaisesRegex(module.UpdateError, "logs for details"):
                await module.Builder(socket).confirm_install(DEVICE, "compile", lambda: OLD[1:], NEW[1:])


if __name__ == "__main__":
    unittest.main()
