#!/usr/bin/env python3
"""
Automated self-test for spire_cloud_server.py on ephemeral localhost ports.
"""

from __future__ import annotations

import asyncio
import json
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import spire_cloud_server as srv


async def send_frame(writer: asyncio.StreamWriter, payload: dict) -> None:
    raw = json.dumps(payload, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    writer.write(struct.pack(">I", len(raw)) + raw)
    await writer.drain()


async def recv_frame(reader: asyncio.StreamReader, timeout: float = 3.0) -> dict:
    hdr = await asyncio.wait_for(reader.readexactly(4), timeout=timeout)
    (length,) = struct.unpack(">I", hdr)
    body = await asyncio.wait_for(reader.readexactly(length), timeout=timeout)
    return json.loads(body.decode("utf-8"))


async def http_get(port: int, path: str) -> tuple[int, dict]:
    reader, writer = await asyncio.open_connection("127.0.0.1", port)
    try:
        req = f"GET {path} HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n".encode("ascii")
        writer.write(req)
        await writer.drain()
        raw = await asyncio.wait_for(reader.read(), timeout=3.0)
        head, _, body = raw.partition(b"\r\n\r\n")
        status_line = head.decode("ascii").splitlines()[0]
        code = int(status_line.split()[1])
        return code, json.loads(body.decode("utf-8"))
    finally:
        writer.close()
        await writer.wait_closed()


class CloudServerTest(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self) -> None:
        self.server = srv.SpireCloudServer(
            host="127.0.0.1",
            port=0,
            health_port=0,
            max_rooms=10,
            idle_timeout=60.0,
        )
        await self.server.start()
        self.tcp_port = self.server.bound_tcp_port
        self.health_port = self.server.bound_health_port

    async def asyncTearDown(self) -> None:
        await self.server.stop()

    async def _connect(self) -> tuple[asyncio.StreamReader, asyncio.StreamWriter]:
        return await asyncio.open_connection("127.0.0.1", self.tcp_port)

    async def test_health_and_full_relay_flow(self) -> None:
        # 1. Health check initial state
        code, body = await http_get(self.health_port, "/health")
        self.assertEqual(code, 200)
        self.assertEqual(body["status"], "ok")
        self.assertEqual(body["activeRooms"], 0)
        self.assertEqual(body["connectedPlayers"], 0)

        # 2. Invalid room code rejected cleanly
        rb, wb = await self._connect()
        await send_frame(wb, {"type": "join_room", "roomCode": "ZZZZZZ", "name": "Bad"})
        resp = await recv_frame(rb)
        self.assertEqual(resp["type"], "welcome")
        self.assertFalse(resp["ok"])
        wb.close()
        await wb.wait_closed()

        # 3. Host creates room
        r1, w1 = await self._connect()
        await send_frame(w1, {
            "type": "create_room",
            "name": "HostAlice",
            "roomName": "CloudTest",
            "seed": 12345,
            "isPublic": True,
        })
        w_resp = await recv_frame(r1)
        self.assertTrue(w_resp["ok"])
        self.assertTrue(w_resp["isHost"])
        self.assertEqual(w_resp["playerId"], 1)
        room_code = w_resp["roomCode"]
        self.assertEqual(len(room_code), 6)
        self.assertEqual(w_resp["lobby"]["roomCode"], room_code)

        # 4. list_rooms exposes created room
        rl, wl = await self._connect()
        await send_frame(wl, {"type": "list_rooms"})
        list_resp = await recv_frame(rl)
        self.assertEqual(list_resp["type"], "room_list")
        self.assertEqual(len(list_resp["rooms"]), 1)
        self.assertEqual(list_resp["rooms"][0]["roomCode"], room_code)
        self.assertTrue(list_resp["rooms"][0]["joinable"])
        wl.close()
        await wl.wait_closed()

        # 5. Gate 1: Host cannot enter char select alone
        await send_frame(w1, {"type": "host_enter_char_select"})
        await send_frame(w1, {"type": "ping", "ts": 99})
        pong = await recv_frame(r1)
        self.assertEqual(pong["type"], "pong")
        self.assertEqual(pong["ts"], 99)

        # 6. Client 2 joins using lowercase room code
        r2, w2 = await self._connect()
        await send_frame(w2, {"type": "join_room", "roomCode": room_code.lower(), "name": "Bob"})
        j_resp = await recv_frame(r2)
        self.assertTrue(j_resp["ok"])
        self.assertFalse(j_resp["isHost"])
        self.assertEqual(j_resp["playerId"], 2)

        h_lobby = await recv_frame(r1)
        self.assertEqual(h_lobby["type"], "lobby_state")
        self.assertEqual(len(h_lobby["lobby"]["members"]), 2)

        # 7. Non-host cannot enter char select
        await send_frame(w2, {"type": "host_enter_char_select"})
        await send_frame(w2, {"type": "ping", "ts": 1})
        self.assertEqual((await recv_frame(r2))["type"], "pong")

        # 8. Host enters char select
        await send_frame(w1, {"type": "host_enter_char_select"})
        s1 = await recv_frame(r1)
        s2 = await recv_frame(r2)
        self.assertEqual(s1["lobby"]["phase"], srv.PHASE_CHAR_SELECT)
        self.assertEqual(s2["lobby"]["phase"], srv.PHASE_CHAR_SELECT)

        # 9. Both pick heroes; only P1 readies -> host_start_game blocked
        await send_frame(w1, {"type": "select_hero", "hero": 0})
        await recv_frame(r1); await recv_frame(r2)
        await send_frame(w2, {"type": "select_hero", "hero": 1})
        await recv_frame(r1); await recv_frame(r2)
        await send_frame(w1, {"type": "set_ready", "ready": True})
        await recv_frame(r1); await recv_frame(r2)

        await send_frame(w1, {"type": "host_start_game"})
        await send_frame(w1, {"type": "ping", "ts": 7})
        self.assertEqual((await recv_frame(r1))["type"], "pong")

        # 10. P2 readies -> host starts game -> both receive start_run & lobby_state
        await send_frame(w2, {"type": "set_ready", "ready": True})
        await recv_frame(r1); await recv_frame(r2)
        await send_frame(w1, {"type": "host_start_game", "seed": 77777})
        st1 = await recv_frame(r1)
        lb1 = await recv_frame(r1)
        st2 = await recv_frame(r2)
        lb2 = await recv_frame(r2)
        self.assertEqual(st1["type"], "start_run")
        self.assertEqual(st1["seed"], 77777)
        self.assertEqual(st2["type"], "start_run")
        self.assertEqual(st2["seed"], 77777)
        self.assertEqual(lb1["lobby"]["phase"], srv.PHASE_IN_GAME)
        self.assertEqual(lb2["lobby"]["phase"], srv.PHASE_IN_GAME)

        # 11. game_cmd relayed to ALL including sender with spoofed actor overwritten & monotonic seq
        fake_cmd = json.dumps({"seq": 999, "actor": 99, "type": 11, "choiceId": "neow_gold"})
        await send_frame(w2, {"type": "game_cmd", "cmd": fake_cmd})
        g1 = await recv_frame(r1)
        g2 = await recv_frame(r2)
        self.assertEqual(g1["type"], "game_cmd")
        self.assertEqual(g2["type"], "game_cmd")
        c1 = json.loads(g1["cmd"])
        c2 = json.loads(g2["cmd"])
        self.assertEqual(c1["actor"], 2)
        self.assertEqual(c1["seq"], 1)
        self.assertEqual(c1, c2)

        # 12. Checksum mismatch broadcasts checksum_mismatch
        await send_frame(w1, {"type": "checksum", "tick": 5, "value": 111})
        await send_frame(w2, {"type": "checksum", "tick": 5, "value": 222})
        mm1 = await recv_frame(r1)
        mm2 = await recv_frame(r2)
        self.assertEqual(mm1["type"], "checksum_mismatch")
        self.assertEqual(mm2["type"], "checksum_mismatch")

        # 13. Disconnect both -> room cleaned up
        w1.close(); await w1.wait_closed()
        await recv_frame(r2)  # lobby_state with host connected=False
        w2.close(); await w2.wait_closed()
        await asyncio.sleep(0.1)
        _, body_after = await http_get(self.health_port, "/health")
        self.assertEqual(body_after["activeRooms"], 0)
        self.assertEqual(body_after["connectedPlayers"], 0)

    async def test_lobby_host_disconnect_closes_room(self) -> None:
        r1, w1 = await self._connect()
        await send_frame(w1, {"type": "create_room", "name": "H", "roomName": "R"})
        room_code = (await recv_frame(r1))["roomCode"]

        r2, w2 = await self._connect()
        await send_frame(w2, {"type": "join_room", "roomCode": room_code, "name": "C"})
        await recv_frame(r2)
        await recv_frame(r1)

        w1.close(); await w1.wait_closed()
        closed_msg = await recv_frame(r2)
        self.assertEqual(closed_msg["type"], "room_closed")
        w2.close(); await w2.wait_closed()


if __name__ == "__main__":
    unittest.main(verbosity=2)
