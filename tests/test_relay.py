import asyncio
import hashlib
import os
import sys
import unittest

from aiohttp import WSServerHandshakeError
from aiohttp.test_utils import TestClient, TestServer

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "cloud"))

import relay  # noqa: E402

TOKEN = "test-token"
WS_PATH = "/remote/acws"
CSRF = {"X-Requested-With": "fetch"}


class RelayTest(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        relay.TOKEN_SHA256 = hashlib.sha256(TOKEN.encode()).hexdigest()
        relay.COMMAND_TIMEOUT = 0.4
        for dev in relay.DEVICES:
            relay.DEVICES[dev] = None
            relay.STATE[dev] = None
            relay.LAST_SEEN[dev] = 0.0
        relay.PENDING.clear()
        self.client = TestClient(TestServer(relay.create_app()))
        await self.client.start_server()

    async def asyncTearDown(self):
        await self.client.close()
        for dev in relay.DEVICES:
            relay.DEVICES[dev] = None
        relay.PENDING.clear()

    def ws(self, dev="ac", token=TOKEN):
        return self.client.ws_connect(
            f"{WS_PATH}?device={dev}", headers={"X-Device-Token": token})

    async def test_rejects_bad_token(self):
        with self.assertRaises(WSServerHandshakeError) as ctx:
            await self.ws(token="wrong")
        self.assertEqual(ctx.exception.status, 403)

    async def test_rejects_unknown_device(self):
        with self.assertRaises(WSServerHandshakeError) as ctx:
            await self.ws(dev="unknown")
        self.assertEqual(ctx.exception.status, 403)

    async def test_state_offline(self):
        resp = await self.client.get("/remote/api/state")
        self.assertEqual(resp.status, 502)
        body = await resp.json()
        self.assertFalse(body["ok"])

    async def test_state_not_synced(self):
        async with self.ws():
            resp = await self.client.get("/remote/api/state")
            self.assertEqual(resp.status, 502)
            self.assertIn("未同步", (await resp.json())["error"])

    async def test_state_cached_after_push(self):
        async with self.ws() as ws:
            await ws.send_json(
                {"t": "state", "state": {"ok": True, "power": False, "degrees": 24}}
            )
            await asyncio.sleep(0.05)
            resp = await self.client.get("/remote/api/state")
            self.assertEqual(resp.status, 200)
            body = await resp.json()
            self.assertEqual(body["degrees"], 24)

    async def test_command_roundtrip(self):
        async with self.ws() as ws:
            async def device():
                msg = await ws.receive()
                cmd = msg.json()
                self.assertEqual(cmd["t"], "cmd")
                self.assertEqual(cmd["ep"], "ac")
                self.assertIn("a=power", cmd["q"])
                await ws.send_json(
                    {"t": "ack", "id": cmd["id"], "code": 200,
                     "body": {"ok": True, "power": True}}
                )

            task = asyncio.create_task(device())
            resp = await self.client.post("/remote/api/ac?a=power", headers=CSRF)
            self.assertEqual(resp.status, 200)
            body = await resp.json()
            self.assertTrue(body["power"])
            await task

    async def test_command_timeout(self):
        async with self.ws() as ws:
            async def swallow():
                await ws.receive()  # 收到命令但不回 ack

            task = asyncio.create_task(swallow())
            resp = await self.client.post("/remote/api/ac?a=power", headers=CSRF)
            self.assertEqual(resp.status, 504)
            await task

    async def test_command_offline(self):
        resp = await self.client.post("/remote/api/ac?a=power", headers=CSRF)
        self.assertEqual(resp.status, 502)
        self.assertIn("离线", (await resp.json())["error"])

    async def test_control_get_with_query_rejected(self):
        resp = await self.client.get("/remote/api/ac?a=power")
        self.assertEqual(resp.status, 405)

    async def test_control_post_without_csrf_header_rejected(self):
        resp = await self.client.post("/remote/api/ac?a=power")
        self.assertEqual(resp.status, 403)

    async def test_state_post_rejected(self):
        resp = await self.client.post("/remote/api/state", headers=CSRF)
        self.assertEqual(resp.status, 405)

    async def test_gate_polling_get_allowed(self):
        resp = await self.client.get("/remote/api/gate")
        self.assertEqual(resp.status, 502)  # 门禁离线，但 GET 空查询放行

    async def test_old_paths_removed(self):
        for path in ("/api/state", "/acws", "/ac/"):
            resp = await self.client.get(path)
            self.assertEqual(resp.status, 404, path)

    async def test_pages(self):
        resp = await self.client.get("/remote/ac/")
        self.assertEqual(resp.status, 200)
        self.assertIn("空调", await resp.text())

        resp = await self.client.get("/remote/gate")
        self.assertEqual(resp.status, 200)
        self.assertIn("门禁", await resp.text())

        resp = await self.client.get("/remote/ac", allow_redirects=False)
        self.assertEqual(resp.status, 302)
        self.assertEqual(resp.headers["Location"], "/remote/ac/")

    async def test_health(self):
        resp = await self.client.get("/health")
        body = await resp.json()
        self.assertFalse(body["ac"])
        self.assertFalse(body["gate"])

        async with self.ws():
            resp = await self.client.get("/health")
            body = await resp.json()
            self.assertTrue(body["ac"])
            self.assertFalse(body["gate"])


if __name__ == "__main__":
    unittest.main()
