"""Verified Gen 1 release cache shared by every configured panel."""
from base64 import b64decode
from datetime import datetime, timezone
from hashlib import file_digest, sha256
import json
import logging
from pathlib import Path
import re
from tempfile import NamedTemporaryFile

import aiohttp
from cryptography.exceptions import InvalidSignature
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec

ROOT = "https://raw.githubusercontent.com/Hollako/smartway-panel/firmware-downloads"
RELEASE_DIR = "smartway_esp32_panel_releases"
CACHE_KEY = "smartway_esp32_panel_firmware_cache"
INVALID = (ValueError, TypeError, KeyError, InvalidSignature, RecursionError)
_LOGGER = logging.getLogger(__name__)


def verify_manifest(encoded):
    if len(encoded) > 1024:
        raise ValueError("Oversized release manifest")
    release = json.loads(encoded)
    sequence, size = release["sequence"], release["size"]
    digest, signature = release["sha256"], release["signature"]
    if (
        type(sequence) is not int or not 1 <= sequence <= 2**31 - 1
        or type(size) is not int or not 512 <= size <= 0x500000
        or not isinstance(digest, str) or not re.fullmatch(r"[0-9a-f]{64}", digest)
        or not isinstance(signature, str) or not re.fullmatch(r"[A-Za-z0-9+/]{1,110}={0,2}", signature)
    ):
        raise ValueError("Invalid release manifest")
    payload = f"smartway_sm43p_g1\n{sequence}\n{size}\n{digest}\n".encode("ascii")
    key = serialization.load_pem_public_key(Path(__file__).with_name("ota_public_key.pem").read_bytes())
    key.verify(b64decode(signature, validate=True), payload, ec.ECDSA(hashes.SHA256()))
    return dict(sequence=sequence, size=size, sha256=digest, signature=signature)


def read_release(folder):
    with (folder / "release.json").open("rb") as stream:
        release = verify_manifest(stream.read(1025))
    path = folder / (release["sha256"] + ".bin")
    with path.open("rb") as stream:
        if stream.seek(0, 2) != release["size"]:
            raise ValueError("Incorrect firmware size")
        stream.seek(0)
        if file_digest(stream, "sha256").hexdigest() != release["sha256"]:
            raise ValueError("Firmware digest mismatch")
    return release, path


def cached_release(folder):
    try:
        return read_release(folder)[0]
    except (OSError, *INVALID):
        return None


def replace_file(path, data):
    stream = NamedTemporaryFile(dir=path.parent, delete=False)
    tmp = Path(stream.name)
    try:
        with stream:
            stream.write(data)
        tmp.replace(path)
    finally:
        tmp.unlink(missing_ok=True)


def activate(folder, release, image):
    if (len(image) != release["size"] or sha256(image).hexdigest() != release["sha256"]
            or image[48:80].split(b"\0")[0] != f"smartway-{release['sequence']}".encode()
            or image[80:112].split(b"\0")[0] != b"smartway_sm43p_g1"):
        raise ValueError("Invalid Gen 1 firmware image")
    folder.mkdir(parents=True, exist_ok=True)
    current = cached_release(folder)
    if current and current["sequence"] >= release["sequence"]:
        return current
    # Existing download grants refer to immutable digest paths. Switch manifest last.
    replace_file(folder / (release["sha256"] + ".bin"), image)
    replace_file(folder / "release.json", json.dumps(release).encode())
    return release


async def fetch(session, relative, limit):
    async with session.get(f"{ROOT}/{relative}", allow_redirects=False,
                           timeout=aiohttp.ClientTimeout(total=90)) as response:
        if response.status != 200:
            raise OSError(f"GitHub HTTP {response.status}")
        data = bytearray()
        async for chunk in response.content.iter_chunked(65536):
            if len(data) + len(chunk) > limit:
                raise ValueError("Download exceeds size limit")
            data.extend(chunk)
        return data


class FirmwareCache:
    def __init__(self, hass, session):
        self.folder = Path(hass.config.path(RELEASE_DIR))
        self.run = hass.async_add_executor_job
        self.session = session
        self.available = None
        self.checked = None
        self.error = None
        self.phase = None

    async def check(self, now=None):
        if self.phase:
            return
        self.phase = "checking"
        self.error = None
        try:
            current = await self.run(cached_release, self.folder)
            self.available = current["sequence"] if current else None
            encoded = await fetch(self.session, "latest.json", 1024)
            release = await self.run(verify_manifest, encoded)
            seq = release["sequence"]
            if seq < 52:
                raise ValueError("Unsupported firmware version")
            if current and seq == self.available and release["sha256"] != current["sha256"]:
                raise ValueError("Conflicting release")
            if not current or seq > self.available:
                self.phase = "downloading"
                name = f"v1.0.{seq - 1}/ota/{release['sha256']}.bin"
                image = await fetch(self.session, name, release["size"])
                self.phase = "verifying"
                saved = await self.run(activate, self.folder, release, image)
                self.available = saved["sequence"]
            self.checked = datetime.now(timezone.utc).isoformat()
        except INVALID:
            self.error = "Firmware verification failed. No update was staged."
        except (aiohttp.ClientError, OSError) as exc:
            self.error = "Could not download or save firmware. Check network and storage."
            _LOGGER.warning("SmartWay firmware check failed (%s): %s", type(exc).__name__, exc)
        finally:
            self.phase = None
