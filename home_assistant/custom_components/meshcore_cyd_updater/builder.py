"""Update a single managed MeshCore CYD configuration through ESPHome Device Builder."""

import asyncio
import re

import yaml
from yaml.nodes import MappingNode, ScalarNode, SequenceNode

TAG = re.compile(r"v[0-9]+[.][0-9]+[.][0-9]+(?:-(?:alpha|beta|rc)[.][0-9]+)?")
PROJECT = "Chanw11/Meshcore-CYD"
REF = "${meshcore_cyd_release}"
ACTIVE = {"queued", "running"}
FAILED = {"failed", "cancelled"}


class UpdateError(Exception):
    """An update could not be started or confirmed."""


def _mapping(node):
    if not isinstance(node, MappingNode):
        raise UpdateError("Expected a YAML mapping in the Device Builder config.")
    result = {}
    for key, value in node.value:
        if not isinstance(key, ScalarNode) or key.value in result:
            raise UpdateError("The Device Builder config contains an ambiguous YAML key.")
        result[key.value] = value
    return result


def _value(node):
    return node.value if isinstance(node, ScalarNode) and node.tag == "tag:yaml.org,2002:str" else None


def replace_release(config, tag):
    """Change the one version scalar while preserving Device Builder's original text."""
    if not isinstance(tag, str) or not TAG.fullmatch(tag):
        raise UpdateError("The update must be a MeshCore CYD release tag.")
    if not isinstance(config, str) or len(config) > 131072:
        raise UpdateError("Device Builder did not return a supported YAML config.")
    try:
        root = _mapping(yaml.compose(config, Loader=yaml.SafeLoader))
    except yaml.YAMLError:
        raise UpdateError("Device Builder returned invalid YAML.") from None
    substitutions = _mapping(root.get("substitutions"))
    current = substitutions.get("meshcore_cyd_release")
    if not TAG.fullmatch(_value(current) or ""):
        raise UpdateError("Use the GitHub Device Builder add-on with meshcore_cyd_release first.")
    package = _mapping(_mapping(root.get("packages")).get("meshcore_cyd"))
    if _value(package.get("url")) != f"https://github.com/{PROJECT}" or _value(package.get("ref")) != REF:
        raise UpdateError("The MeshCore package does not use the release substitution.")
    files = package.get("files")
    if not isinstance(files, SequenceNode) or [_value(file) for file in files.value] != ["firmware.yaml"]:
        raise UpdateError("Expected the published MeshCore CYD firmware package.")
    components = root.get("external_components")
    if not isinstance(components, SequenceNode) or not any(
        _value(_mapping(node).get("source")) == f"github://{PROJECT}@{REF}" for node in components.value
    ):
        raise UpdateError("The MeshCore external components do not use the release substitution.")

    start, end = current.start_mark.index, current.end_mark.index
    old = current.value
    token = config[start:end]
    if token not in {old, f'"{old}"', f"'{old}'"}:
        raise UpdateError("Use a literal release tag on the meshcore_cyd_release line.")
    if token != old:
        tag = token[0] + tag + token[-1]
    return config[:start] + tag + config[end:]


class Builder:
    """A serial command stream on the authenticated Device Builder WebSocket."""

    def __init__(self, socket):
        self.socket = socket
        self.message_id = 0

    async def command(self, command, **args):
        self.message_id += 1
        request_id = str(self.message_id)
        async with asyncio.timeout(30):
            await self.socket.send_json({"command": command, "message_id": request_id, "args": args})
            while True:
                response = await self.socket.receive_json()
                if response.get("message_id") != request_id:
                    continue
                if "error_code" in response:
                    if response["error_code"] == "precondition_failed":
                        raise UpdateError("The device YAML changed in Device Builder. Try the update again.")
                    # Error details and build output can contain the user's YAML or credentials.
                    raise UpdateError(f"Device Builder rejected {command}. Check its device logs.")
                if "result" in response:
                    return response["result"]

    async def jobs(self, configuration):
        jobs = await self.command("firmware/get_jobs", configuration=configuration)
        if not isinstance(jobs, list) or any(not isinstance(job, dict) for job in jobs):
            raise UpdateError("Device Builder did not return its firmware job list.")
        return [job for job in jobs if job.get("configuration") == configuration]

    async def ensure_idle(self, configuration):
        if any(job.get("status") in ACTIVE for job in await self.jobs(configuration)):
            raise UpdateError("Device Builder already has an active job for this CYD.")

    async def queue_install(self, configuration, tag):
        await self.ensure_idle(configuration)
        config = await self.command("devices/get_config", configuration=configuration)
        edited = await asyncio.to_thread(replace_release, config, tag)
        if edited != config:
            await self.command("devices/update_config", configuration=configuration,
                               expected=config, content=edited)
        await self.ensure_idle(configuration)
        confirmed = await self.command("devices/get_config", configuration=configuration)
        if not isinstance(confirmed, str) or confirmed.rstrip("\r\n") != edited.rstrip("\r\n"):
            raise UpdateError("Device Builder's config changed before install. Review its device YAML.")
        job = await self.command("firmware/install", configuration=configuration, port="OTA")
        if not isinstance(job, dict) or not isinstance(job.get("job_id"), str) or not job["job_id"]:
            raise UpdateError("Device Builder did not confirm the job. Check its queue before retrying.")
        return job["job_id"]

    async def confirm_install(self, configuration, compile_id, installed, version):
        async with asyncio.timeout(1800):
            while True:
                for job in await self.jobs(configuration):
                    if (job.get("job_id") == compile_id or job.get("depends_on") == compile_id) and job.get(
                        "status"
                    ) in FAILED:
                        raise UpdateError("Device Builder could not finish the update. Open its logs for details.")
                if installed() == version:
                    return
                await asyncio.sleep(5)
