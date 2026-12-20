"""Exercise the actual cache with signed fixtures and no HA instance or network."""
import asyncio
from base64 import b64encode
from hashlib import sha256
import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
from types import SimpleNamespace
from unittest import IsolatedAsyncioTestCase
from unittest.mock import AsyncMock, patch

from cryptography.hazmat.primitives import hashes
from cryptography.hazmat.primitives.asymmetric import ec

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "custom_components/smartway_esp32_panel"))
import firmware_cache as fw


class CacheTests(IsolatedAsyncioTestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        hass = SimpleNamespace(config=SimpleNamespace(path=lambda _: tmp.name),
                               async_add_executor_job=asyncio.to_thread)
        self.cache = fw.FirmwareCache(hass, None)
        self.key = ec.generate_private_key(ec.SECP256R1())
        self.enterContext(patch.object(fw.serialization, "load_pem_public_key",
                                       return_value=self.key.public_key()))
        self.fetch = self.enterContext(patch.object(fw, "fetch", new_callable=AsyncMock))

    def fixture(self, seq):
        image = bytearray(1024)
        version = f"smartway-{seq}".encode()
        image[48:48+len(version)] = version
        project = b"smartway_sm43p_g1"
        image[80:80+len(project)] = project
        digest = sha256(image).hexdigest()
        data = f"smartway_sm43p_g1\n{seq}\n1024\n{digest}\n".encode()
        signature = self.key.sign(data, ec.ECDSA(hashes.SHA256()))
        return json.dumps(dict(sequence=seq, size=1024, sha256=digest,
                               signature=b64encode(signature).decode())).encode(), image

    async def stage(self, seq):
        self.fetch.side_effect = self.fixture(seq)
        await self.cache.check()
        self.assertIsNone(self.cache.error)
        self.assertEqual(fw.read_release(self.cache.folder)[0]["sequence"], seq)

    async def test_upgrade_and_no_repeat_or_downgrade(self):
        await self.stage(77)
        await self.stage(84)
        self.assertTrue(self.fetch.call_args.args[1].startswith("v1.0.83/ota/"))
        for seq in (84, 77):
            self.fetch.side_effect = [self.fixture(seq)[0]]
            await self.cache.check()
            self.assertIsNone(self.cache.error)
            self.assertEqual(self.cache.available, 84)
        self.assertEqual(self.fetch.await_count, 6)

    async def test_reject_untrusted_or_incomplete_packages(self):
        await self.stage(77)
        manifest, image = self.fixture(84)
        invalid = json.loads(manifest)
        invalid["sequence"] = 85
        for responses in ([json.dumps(invalid).encode()], [manifest, image[:-1]],
                          [manifest, bytes(1024)], [TimeoutError()], [b"{}"]):
            self.fetch.side_effect = responses
            await self.cache.check()
            self.assertTrue(self.cache.error)
            self.assertIsNone(self.cache.phase)
            self.assertEqual(fw.read_release(self.cache.folder)[0]["sequence"], 77)

    async def test_corrupt_cached_binary_repaired(self):
        await self.stage(84)
        fw.read_release(self.cache.folder)[1].write_bytes(b"bad")
        await self.stage(84)

    async def test_simultaneous_checks_share_one_request(self):
        self.fetch.side_effect = self.fixture(84)
        await asyncio.gather(self.cache.check(), self.cache.check())
        self.assertEqual(self.fetch.await_count, 2)
        self.assertEqual(self.cache.available, 84)
