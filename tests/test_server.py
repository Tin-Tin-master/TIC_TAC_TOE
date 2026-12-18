#!/usr/bin/env python3
"""Իրական server-ի TCP ստուգումներ. միայն Python-ի ստանդարտ գրադարան։"""
import argparse
from collections import deque
from pathlib import Path
import select
import socket
import subprocess
import tempfile
import time
import unittest

SERVER = Path(__file__).resolve().parents[1] / "server"


class Peer:
    def __init__(self, port):
        self.socket = socket.create_connection(("127.0.0.1", port), timeout=3)
        self.buffer = b""
        self.lines = deque()

    def send(self, line):
        self.socket.sendall(line.encode("ascii") + b"\n")

    def receive(self, timeout=2):
        if self.lines:
            return self.lines.popleft()
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if not select.select([self.socket], [], [], max(0, deadline - time.monotonic()))[0]:
                break
            data = self.socket.recv(8192)
            if not data:
                raise EOFError("Connection closed")
            self.buffer += data
            while b"\n" in self.buffer:
                line, self.buffer = self.buffer.split(b"\n", 1)
                self.lines.append(line.decode("ascii"))
            if self.lines:
                return self.lines.popleft()
        raise TimeoutError("No complete protocol line")

    def expect(self, expected):
        deadline = time.monotonic() + 3
        seen = []
        while time.monotonic() < deadline:
            line = self.receive(max(0.01, deadline - time.monotonic()))
            seen.append(line)
            if line == expected:
                return
        raise AssertionError((expected, seen))

    def drain(self):
        lines = []
        while True:
            try:
                lines.append(self.receive(0.05))
            except TimeoutError:
                return lines

    def close(self):
        self.socket.close()


class ServerTests(unittest.TestCase):
    def setUp(self):
        with socket.socket() as probe:
            probe.bind(("127.0.0.1", 0))
            self.port = probe.getsockname()[1]
        self.errors = tempfile.TemporaryFile()
        self.process = subprocess.Popen(
            [str(SERVER), "--bind", "127.0.0.1", "--port", str(self.port)],
            stdout=subprocess.PIPE, stderr=self.errors)
        self.peers = []
        self.assertTrue(select.select([self.process.stdout], [], [], 5)[0], "Server did not start")
        startup = self.process.stdout.readline()
        self.assertIn(b"listening", startup)

    def tearDown(self):
        # SIGTERM-ը ստուգում է նաև server-ի կարգավորված մաքրումը։
        self.process.terminate()
        self.process.communicate(timeout=5)
        for peer in self.peers:
            peer.close()
        self.errors.seek(0)
        errors = self.errors.read().decode(errors="replace")
        self.errors.close()
        self.assertEqual(self.process.returncode, 0, errors)
        self.assertEqual(errors, "")

    def connect(self):
        peer = Peer(self.port)
        self.peers.append(peer)
        return peer

    def pair(self, n=3, k=3, configure_first=True):
        x = self.connect()
        x.expect("WELCOME X")
        if configure_first:
            x.send(f"CONFIG {n} {k}")
            x.expect(f"CONFIGURED {n} {k}")
        o = self.connect()
        o.expect("WELCOME O")
        if not configure_first:
            self.assertNotIn("START", x.drain() + o.drain())
            x.send(f"CONFIG {n} {k}")
            x.expect(f"CONFIGURED {n} {k}")
            o.expect(f"CONFIGURED {n} {k}")
        state = f"STATE {'.' * (n*n)} X"
        for peer in (x, o):
            peer.expect("START")
            peer.expect(state)
        return x, o

    def move(self, pair, player, index, board, turn):
        pair[player].send(f"MOVE {index}")
        pair[player].expect("OK MOVE")
        for peer in pair:
            peer.expect(f"STATE {board} {turn}")

    def play(self, pair, sequence):
        board = ["."] * 9
        for step, index in enumerate(sequence):
            player = step % 2
            board[index] = "XO"[player]
            turn = "-" if step == len(sequence) - 1 else "OX"[player]
            self.move(pair, player, index, "".join(board), turn)

    def test_moves_and_errors(self):
        pair = self.pair()
        x, o = pair
        o.send("MOVE 0"); o.expect("ERROR NOT YOUR TURN")
        self.move(pair, 0, 4, "....X....", "O")
        x.send("MOVE 0"); x.expect("ERROR NOT YOUR TURN")
        o.send("MOVE 4"); o.expect("ERROR OCCUPIED")
        for invalid in (-1, 9):
            o.send(f"MOVE {invalid}"); o.expect("ERROR INVALID MOVE")
        self.move(pair, 1, 0, "O...X....", "X")

    def test_win_and_rematch(self):
        pair = self.pair()
        self.play(pair, (0, 3, 1, 4, 2))
        for peer in pair:
            peer.expect("END WIN X")
        pair[0].send("MOVE 8"); pair[0].expect("ERROR GAME OVER")
        pair[0].send("REMATCH"); pair[0].expect("REMATCH WAIT")
        pair[1].expect("REMATCH ASK")
        self.assertNotIn("START", pair[0].drain())
        pair[1].send("REMATCH")
        for peer in pair:
            peer.expect("START"); peer.expect("STATE ......... X")
        self.move(pair, 0, 8, "........X", "O")

    def test_draw(self):
        pair = self.pair()
        self.play(pair, (0, 1, 2, 4, 3, 5, 7, 6, 8))
        for peer in pair:
            peer.expect("END DRAW")

    def test_config_after_second_join(self):
        pair = self.pair(4, 3, configure_first=False)
        self.move(pair, 0, 15, "." * 15 + "X", "O")

    def test_rules_locked_while_playing(self):
        pair = self.pair(4, 3)
        pair[0].send("CONFIG 5 4"); pair[0].expect("ERROR GAME ALREADY STARTED")
        pair[1].send("CONFIG 5 4"); pair[1].expect("ERROR NOT CONFIGURATOR")
        self.move(pair, 0, 0, "X" + "." * 15, "O")

    def test_malformed_and_early_commands(self):
        x = self.connect(); x.expect("WELCOME X")
        for command in ("CONFIG 2 2", "CONFIG 33 3", "CONFIG 3 4", "CONFIG 3", "CONFIG 4 3 extra"):
            x.send(command); x.expect("ERROR INVALID CONFIG")
        x.send("CONFIG 3 3"); x.expect("CONFIGURED 3 3")
        x.send("MOVE 0"); x.expect("ERROR NOT STARTED")
        for command in ("MOVE", "MOVE 1 2", "MOVE 1x", "MOVE 999999999999999999999"):
            x.send(command); x.expect("ERROR INVALID MOVE")
        x.send("MOVEMENT 0"); x.expect("ERROR UNKNOWN COMMAND")
        x.send("REMATCH"); x.expect("ERROR REMATCH NOT AVAILABLE")

    def test_fragmented_and_coalesced_lines(self):
        x, o = self.pair()
        x.socket.sendall(b"MO")
        self.assertEqual(x.drain(), [])
        x.socket.sendall(b"VE 0\r\nMOVE 1\n")
        x.expect("OK MOVE"); x.expect("STATE X........ O")
        x.expect("ERROR NOT YOUR TURN")
        o.expect("STATE X........ O")

    def test_maximum_board(self):
        pair = self.pair(32, 32)
        self.move(pair, 0, 1023, "." * 1023 + "X", "O")
        self.move(pair, 1, 0, "O" + "." * 1022 + "X", "X")

    def test_disconnect_requeue_and_room_isolation(self):
        first = self.pair()
        second = self.pair()
        first[0].close()
        survivor = first[1]
        survivor.expect("END OPPONENT_LEFT")
        survivor.expect("WELCOME X")
        survivor.expect("WAIT")
        survivor.send("MOVE 0"); survivor.expect("ERROR NOT STARTED")
        newcomer = self.connect(); newcomer.expect("WELCOME O")
        self.assertNotIn("START", newcomer.drain())
        survivor.send("CONFIG 4 3")
        for peer in (survivor, newcomer):
            peer.expect("CONFIGURED 4 3"); peer.expect("START")
            peer.expect("STATE ................ X")
        self.move((survivor, newcomer), 0, 15, "." * 15 + "X", "O")
        self.assertEqual(second[0].drain(), [])
        self.assertEqual(second[1].drain(), [])
        self.move(second, 0, 4, "....X....", "O")
        survivor.close()
        newcomer.expect("END OPPONENT_LEFT"); newcomer.expect("WELCOME X")

    def test_capacity(self):
        for _ in range(10):
            self.pair()
        extra = self.connect()
        extra.expect("ERROR SERVER FULL")
        with self.assertRaises(EOFError): extra.receive()

    def test_invalid_frames_disconnect_only_sender(self):
        for payload in (b"MOVE\x00 0\n", b"A" * 1284):
            x = self.connect(); x.expect("WELCOME X"); x.drain()
            x.socket.sendall(payload)
            with self.assertRaises(EOFError): x.receive()
            self.assertIsNone(self.process.poll())

    def test_descriptor_reuse(self):
        for _ in range(25):
            x = self.connect(); x.expect("WELCOME X")
            x.send("QUIT")
            try:
                while True: x.receive()
            except EOFError:
                pass
            x.close()
        self.move(self.pair(), 0, 1, ".X.......", "O")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--server", type=Path, default=SERVER)
    args, rest = parser.parse_known_args()
    SERVER = args.server.resolve()
    unittest.main(argv=[__file__, *rest], verbosity=2)
