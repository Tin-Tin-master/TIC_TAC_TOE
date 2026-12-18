#!/usr/bin/env python3
"""Իրական ncurses client-ի ստեղնաշարի, մկնիկի և resize-ի ստուգում PTY-ով։"""
import argparse
import errno
import fcntl
import os
from pathlib import Path
import pty
import select
import signal
import socket
import struct
import subprocess
import termios
import time
import unittest

CLIENT = Path(__file__).resolve().parents[1] / "client"


class TerminalClient:
    def __init__(self, n=3, k=3):
        self.listener = socket.socket()
        self.listener.bind(("127.0.0.1", 0))
        self.listener.listen(1)
        self.listener.settimeout(5)
        port = self.listener.getsockname()[1]
        self.master, self.slave = pty.openpty()
        self.before = termios.tcgetattr(self.slave)
        self.resize(30, 100, notify=False)
        environment = dict(os.environ, TERM="xterm-256color")
        self.process = subprocess.Popen(
            [str(CLIENT), "--port", str(port), "--n", str(n), "--k", str(k)],
            stdin=self.slave, stdout=self.slave, stderr=self.slave, env=environment)
        self.socket, _ = self.listener.accept()
        self.socket.setblocking(False)
        os.set_blocking(self.master, False)
        self.network_buffer = b""
        self.output = bytearray()

    def resize(self, rows, columns, notify=True):
        fcntl.ioctl(self.slave, termios.TIOCSWINSZ, struct.pack("HHHH", rows, columns, 0, 0))
        if notify:
            self.process.send_signal(signal.SIGWINCH)

    def drain_terminal(self):
        while select.select([self.master], [], [], 0)[0]:
            try:
                data = os.read(self.master, 65536)
                if not data:
                    break
                self.output.extend(data)
            except OSError as error:
                if error.errno in (errno.EAGAIN, errno.EIO):
                    break
                raise

    def settle(self):
        # Սպասումը ծառայում է UI-ի 50ms poll շրջանն ավարտելուն և PTY-ն դատարկելուն։
        deadline = time.monotonic() + 0.18
        while time.monotonic() < deadline:
            select.select([self.master], [], [], min(0.02, deadline - time.monotonic()))
            self.drain_terminal()

    def send(self, *lines):
        self.socket.sendall(("\n".join(lines) + "\n").encode("ascii"))
        self.settle()

    def key(self, data):
        os.write(self.master, data)

    def expect_render(self, expected, since):
        """Սպասում ենք միայն terminal-ի output-ին. keyboard input չենք ուղարկում։"""
        deadline = time.monotonic() + 1.0
        while time.monotonic() < deadline:
            self.drain_terminal()
            if expected in self.output[since:]:
                return
            select.select([self.master], [], [], max(0, deadline - time.monotonic()))
        raise AssertionError(f"Screen did not update while idle: {bytes(self.output[since:])!r}")

    def command(self, timeout=3):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if b"\n" in self.network_buffer:
                line, self.network_buffer = self.network_buffer.split(b"\n", 1)
                return line.decode("ascii")
            ready = select.select([self.socket, self.master], [], [], max(0, deadline - time.monotonic()))[0]
            if self.master in ready:
                self.drain_terminal()
            if self.socket in ready:
                data = self.socket.recv(4096)
                if not data:
                    raise EOFError(f"Client exited: {self.process.poll()}, terminal={bytes(self.output[-800:])!r}")
                self.network_buffer += data
        raise TimeoutError(f"No client command; terminal={bytes(self.output[-800:])!r}")

    def start(self, n=3, k=3, role="X"):
        self.send(f"WELCOME {role}", "SETTINGS 3 3", "WAIT")
        if role == "X":
            expected = f"CONFIG {n} {k}"
            actual = self.command()
            if actual != expected:
                raise AssertionError((actual, expected))
        self.send(f"CONFIGURED {n} {k}", "START", f"STATE {'.' * (n*n)} X")

    def close(self):
        if self.process.poll() is None:
            self.key(b"q")
            self.settle()
            try:
                self.process.wait(timeout=3)
            except subprocess.TimeoutExpired:
                self.process.kill()
                self.process.wait()
        self.drain_terminal()
        restored = termios.tcgetattr(self.slave)
        self.socket.close()
        self.listener.close()
        os.close(self.master)
        os.close(self.slave)
        return restored


class ClientTerminalTests(unittest.TestCase):
    def setUp(self):
        self.client = None

    def tearDown(self):
        if self.client:
            restored = self.client.close()
            self.assertEqual(self.client.process.returncode, 0, bytes(self.client.output[-1000:]))
            self.assertEqual(restored[3] & (termios.ECHO | termios.ICANON),
                             self.client.before[3] & (termios.ECHO | termios.ICANON))

    def test_keyboard_mouse_errors_and_rematch(self):
        client = self.client = TerminalClient()
        client.start()
        client.key(b"4")
        self.assertEqual(client.command(), "MOVE 4")
        client.send("OK MOVE")
        client.key(b" ")
        with self.assertRaises(TimeoutError): client.command(0.15)
        client.send("STATE ....X.... O")
        client.key(b"0")
        with self.assertRaises(TimeoutError): client.command(0.15)
        client.send("STATE O...X.... X")
        # SGR mouse-ի կոորդինատները 1-ից են. սա առաջին տողի երկրորդ վանդակն է։
        client.key(b"\x1b[<0;7;9M")
        self.assertEqual(client.command(), "MOVE 1")
        client.send("ERROR OCCUPIED")
        client.key(b"2")
        self.assertEqual(client.command(), "MOVE 2")
        client.send("OK MOVE", "STATE XXXOO.... -", "END WIN X")
        client.key(b"r")
        self.assertEqual(client.command(), "REMATCH")
        client.send("REMATCH WAIT", "START", "STATE ......... X")
        client.key(b"0")
        self.assertEqual(client.command(), "MOVE 0")

    def test_remote_moves_render_without_any_keyboard_input(self):
        client = self.client = TerminalClient()
        client.start(role="O")
        for state, expected in (("....X.... O", b"[ X]"),
                                ("O...X.... X", b"[ O]")):
            mark = len(client.output)
            client.socket.sendall(f"STATE {state}\n".encode("ascii"))
            client.expect_render(expected, mark)
        # O-ն CONFIG չի ուղարկում, և թեստի ամբողջ ընթացքում ոչ մի ստեղն չի սեղմվել։
        with self.assertRaises(TimeoutError):
            client.command(0.1)

    def test_large_board_and_resize(self):
        client = self.client = TerminalClient(32, 3)
        client.start(32, 3)
        # 64-ից ավելի ստեղների մնացորդը պետք է մշակվի առանց նոր ստեղնի։
        client.key(b"s" * 100 + b"d" * 100)
        client.settle()
        client.key(b" ")
        self.assertEqual(client.command(), "MOVE 1023")
        client.send("OK MOVE", "STATE " + "." * 1023 + "X O")
        mark = len(client.output)
        client.resize(10, 25)
        client.expect_render(b"Enlarge terminal", mark)
        self.assertIsNone(client.process.poll())
        mark = len(client.output)
        client.resize(40, 120)
        client.expect_render(b"View follows cursor", mark)
        self.assertIsNone(client.process.poll())
        # SIGTERM-ի դեպքում ևս endwin()-ը պետք է վերականգնի terminal-ը։
        client.process.send_signal(signal.SIGTERM)
        client.process.wait(timeout=3)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--client", type=Path, default=CLIENT)
    args, rest = parser.parse_known_args()
    CLIENT = args.client.resolve()
    unittest.main(argv=[__file__, *rest], verbosity=2)
