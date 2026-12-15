import socket
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch


BOTS = Path(__file__).resolve().parents[1] / "NetCraft" / "CraftBot"
with patch.object(sys, "path", [str(BOTS), str(BOTS.parent), *sys.path]):
    import builder
    from craftbot import CraftBot, Player
    from humanoidbot import HumanoidBot
    from world import load_generator


class BotBehaviorTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dll = load_generator()
        cls.plaza = builder.make_park({(0, 40, -12): 1}, ["plaza", "worksites"])

    def bot(self, kind=CraftBot):
        bot = kind()
        bot.world.dll = self.dll
        bot.id = 4
        bot.spawn = (0, 182, 0)
        bot.players[4] = Player(4, position=(*bot.spawn, 0, 0))
        self.messages = []
        bot.send = self.messages.append
        for p, q in builder.CORNER_SIGNS:
            key = (min(0, p), min(0, q))
            bot.world.cache[key] = {}
            bot.loaded_chunks.add(key)
        for (x, y, z), block in self.plaza.items():
            bot.world.cache[x // 32, z // 32][x, y, z] = block
        return bot

    def test_server_boundary_selects_classic_terrain_before_spawn(self):
        bot = self.bot()
        bot.handle_command("WG,256")
        river = bot.world.get_chunk(16, 0)
        bot.handle_command("WG,700")
        classic = bot.world.get_chunk(16, 0)
        self.assertNotEqual(river, classic)
        bot.handle_command("WG,256")
        self.assertEqual(bot.world.get_chunk(16, 0), river)

    def test_worker_walks_mines_and_waits_for_confirmation(self):
        bot = self.bot()
        with patch("craftbot.monotonic", return_value=0) as clock:
            for _ in range(40):
                bot.patrol_step()
                if self.messages[-1].startswith("MB,"):
                    break
            self.assertEqual(self.messages[-1], "MB,20,182,4")
            bot.patrol_step()
            self.assertEqual(self.messages[-1], "MB,20,182,4")
            clock.return_value = 5
            bot.patrol_step()
            bot.patrol_step()
            self.assertEqual(self.messages[-1], "B,20,182,4,0")
            self.assertEqual(bot.get_block(20, 182, 4), 46)
            bot.handle_command("I,46")
            bot.patrol_step()
            self.assertEqual(bot.get_block(20, 182, 4), 0)
            self.assertEqual(self.messages[-1], "B,25,181,4,46")
            self.assertEqual(bot.get_block(25, 181, 4), 0)
            bot.handle_command("J,25,181,4,46,1")
            self.assertEqual(bot.get_block(25, 181, 4), 46)

    def test_worker_rechecks_markers_and_rejected_edits(self):
        bot = self.bot()
        bot.player.position = (22, 182, 6, 0, 0)
        with patch("craftbot.monotonic", side_effect=[0, 5]):
            bot.patrol_step()
            bot.patrol_step()
        bot.handle_command("B,0,0,20,182,4,0")
        bot.handle_command("T,Invalid block edit.")
        bot.handle_command("B,0,0,25,181,8,4")
        bot.patrol_step()
        self.assertEqual(self.messages[-1], "MB,20,182,6")
        bot.handle_command("B,0,0,23,181,3,0")
        self.messages.clear()
        bot.patrol_step()
        self.assertFalse(any(line.startswith(("MB,", "B,")) for line in self.messages))

    def test_guard_pursues_then_returns_and_workers_defend(self):
        guard = self.bot(HumanoidBot)
        guard.handle_command("ZN,1")
        guard.handle_command("M,8,6,181,0,0,-,0,0,3")
        for _ in range(5):
            guard.patrol_step()
        self.assertEqual(self.messages[-1], "ZA,8")
        guard.handle_command("MD,8")
        for _ in range(5):
            guard.patrol_step()
        self.assertEqual(guard.player.position[:3], guard.spawn)
        worker = self.bot()
        worker.handle_command("ZN,1")
        worker.handle_command("M,3,0,181,2,0,-,0,0,2")
        worker.patrol_step()
        self.assertEqual(self.messages[-1], "ZA,3")
        worker.handle_command("M,3,0,181,2,0,-,1,0,0")
        worker.patrol_step()
        self.assertNotEqual(self.messages[-1], "ZA,3")


class CraftBotJoinTests(unittest.TestCase):
    def test_guest_join_from_another_working_directory(self):
        with tempfile.TemporaryDirectory() as cwd, socket.socket() as server:
            server.bind(("127.0.0.1", 0))
            server.listen()
            server.settimeout(5)
            host, port = server.getsockname()
            for name in ("SnakeBot", "MakerBot", "TerraformBot", "HumanoidBot"):
                with self.subTest(name=name), subprocess.Popen(
                    [sys.executable, BOTS / f"{name.lower()}.py", host, str(port)],
                    cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
                ) as bot:
                    try:
                        conn, _ = server.accept()
                        with conn, conn.makefile("rb") as reader:
                            conn.settimeout(5)
                            self.assertEqual(reader.readline(), b"V,1\n")
                            self.assertEqual(reader.readline(), f"T,/nick {name}\n".encode())
                            conn.sendall(b"U,7,-19,")
                            conn.sendall(b"242,-3,0,0\nN,7,guest7\nH\n")
                            self.assertEqual(reader.readline(), b"P,-19.000000,242.000000,-3.000000,0.000000,0.000000\n")
                            if name == "TerraformBot":
                                self.assertEqual(reader.readline(), b"T,Terraformbot ready for action.\n")
                            if name == "HumanoidBot":
                                # Day, wildlife, a pacified zombie and a distant zombie are ignored.
                                conn.sendall(b"ZN,0\nM,10,-19,241,-6,0,aaaaaa...aaaaaa,0,0,3\n"
                                             b"ZN,1\nM,11,-19,41,-6,0,-,0,1\n"
                                             b"M,12,-19,241,-6,0,aaaaaa...aaaaaa,1,0,0\n"
                                             b"M,13,-19,241,-20,0,aaaaaa...aaaaaa,0,0,3\n"
                                             b"M,14,-19,241,-6,0,aaaaaa...aaaaaa,0,0,2\n")
                                self.assertTrue(reader.readline().startswith(b"P,-19.000000,242.000000,-3.000000,"))
                                self.assertEqual(reader.readline(), b"ZA,14\n")
                            else:
                                # A zero-height respawn must use the edited terrain, not y=0.
                                conn.sendall(b"U,7,10,0,10,0,0\n")
                                self.assertEqual(reader.readline(), b"C,0,0,0\n")
                                for x, z in ((10, 10), (9, 10), (11, 10), (10, 9), (10, 11)):
                                    conn.sendall(f"B,0,0,{x},240,{z},6\n".encode())
                                conn.sendall(b"B,0,0,10,248,10,16\nC,0,0\n")
                                self.assertEqual(reader.readline(), b"P,10.000000,242.000000,10.000000,0.000000,0.000000\n")
                                if name == "TerraformBot":
                                    self.assertEqual(reader.readline(), b"T,Terraformbot ready for action.\n")
                                cmd, x, y, z, _, _ = reader.readline().decode().split(",")
                                self.assertEqual((cmd, float(y)), ("P", 242))
                                self.assertEqual(abs(float(x) - 10) + abs(float(z) - 10), 1)
                        stdout, stderr = bot.communicate(timeout=5)
                        self.assertEqual(bot.returncode, 0, stderr)
                        self.assertIn("as player 7", stdout)
                    finally:
                        if bot.poll() is None:
                            bot.kill()
