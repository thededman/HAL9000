#!/usr/bin/env python3
"""A stand-in door board, for testing HAL Zero's door command with no hardware and no garage.

    python3 tools/fake_door.py --config ROOT/config.txt [--port 9031] [--mode MODE]
                               [--door1 "the pod bay doors"] [--door2 "the workshop"]

It makes a key of its own, writes the door settings HAL Zero needs into ROOT/config.txt (a
scratch settings file for the simulator: never your real one), and then answers as the board's
firmware does (lib/hal_core/src/hal_door.h). A press is only printed: PRESSED 1.

Modes:
  ok        checks the proof like the real board: OK n, or NO key / stale / busy / locked / what
  wrongkey  holds a different key from the one it wrote: every press is NO key
  unset     has no key at all: NO unset
  silent    takes the call and says nothing
  garbled   answers as something that isn't a door board
  mute      offers a number, then never answers the press
Stdlib only. The key is never printed.
"""
import argparse
import hashlib
import hmac
import os
import re
import secrets
import socket
import sys
import time

NONCE_S, REST_S, LOCK_S, STRIKES = 10.0, 3.0, 60.0, 5
_PRESS = re.compile(r"PRESS ([12]) ([0-9a-f]{64})")


def proof(key_hex: str, nonce_hex: str, button: int) -> str:
    """HMAC-SHA256(key, "PRESS <button> <nonce>"), as hex: what HAL Zero must send."""
    return hmac.new(bytes.fromhex(key_hex), f"PRESS {button} {nonce_hex}".encode(), hashlib.sha256).hexdigest()


class Gate:
    """The board's rules, as hal::DoorGate has them: a number is good once and for ten seconds,
    three seconds' rest between presses, a minute's lock after five wrong proofs in a row."""

    def __init__(self, key_hex: str):
        self.key, self.nonce, self.nonce_at = key_hex, "", 0.0
        self.pressed_at, self.locked_at, self.strikes = None, None, 0

    def greet(self, random16: bytes, now: float) -> str:
        self.nonce, self.nonce_at = random16.hex(), now
        return "NONCE " + self.nonce

    def on_line(self, line: str, now: float) -> tuple[int, str]:
        """(the button to press or 0, the reply)."""
        if not self.key:
            return 0, "NO unset"
        m = _PRESS.fullmatch(line.rstrip("\r"))
        if not m:
            return 0, "NO what"
        button, nonce, self.nonce = int(m.group(1)), self.nonce, ""
        if self.locked_at is not None and now - self.locked_at < LOCK_S:
            return 0, "NO locked"
        self.locked_at = None
        if not nonce or now - self.nonce_at > NONCE_S:
            return 0, "NO stale"
        if not hmac.compare_digest(m.group(2), proof(self.key, nonce, button)):
            self.strikes += 1
            if self.strikes >= STRIKES:
                self.locked_at, self.strikes = now, 0
            return 0, "NO key"
        self.strikes = 0
        if self.pressed_at is not None and now - self.pressed_at < REST_S:
            return 0, "NO busy"
        self.pressed_at = now
        return button, f"OK {button}"


def config_lines(port: int, key: str, door1: str, door2: str) -> str:
    text = f"door_host=127.0.0.1\ndoor_port={port}\ndoor_key={key}\n"
    return text + "".join(f"door{n}={name}\n" for n, name in ((1, door1), (2, door2)) if name)


def write_config(path: str, lines: str) -> None:
    """Put the door settings in a scratch settings file, replacing any earlier ones (private)."""
    try:
        with open(path) as f:
            kept = [line for line in f.read().splitlines() if not re.match(r"\s*(door_host|door_port|door_key|door1|door2)\s*=", line)]
    except FileNotFoundError:
        kept = []
    fd = os.open(path + ".new", os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "w") as f:
        f.write("".join(line + "\n" for line in kept) + lines)
    os.replace(path + ".new", path)


def read_line(conn, seconds: float):
    conn.settimeout(seconds)
    data = b""
    try:
        while b"\n" not in data and len(data) < 200:
            chunk = conn.recv(200)
            if not chunk:
                break
            data += chunk
    except OSError:
        pass
    return data.split(b"\n")[0].decode("ascii", "replace") if b"\n" in data else None


def serve(port: int, gate: Gate, mode: str, say=print) -> None:
    with socket.socket() as server:
        server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        server.bind(("127.0.0.1", port))
        server.listen(4)
        say(f"door stand-in: listening on 127.0.0.1:{port} ({mode})")
        while True:
            conn, _ = server.accept()
            with conn:
                if mode == "silent":
                    say("door stand-in: a caller, and not a word to him")
                    read_line(conn, 6)
                    continue
                if mode == "garbled":
                    conn.sendall(b"HTTP/1.1 400 Bad Request\n")
                    continue
                conn.sendall((gate.greet(secrets.token_bytes(16), time.monotonic()) + "\n").encode())
                line = read_line(conn, 5)
                if line is None:
                    say("door stand-in: the caller said nothing")
                    continue
                if mode == "mute":
                    say("door stand-in: asked, and no answer given")
                    time.sleep(6)
                    continue
                button, reply = gate.on_line(line, time.monotonic())
                say(f"PRESSED {button}" if button else f"REFUSED {reply}")
                conn.sendall((reply + "\n").encode())


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description="A stand-in door board for the simulator.")
    ap.add_argument("--config", required=True, help="the simulator's scratch config.txt: the door settings are written into it")
    ap.add_argument("--port", type=int, default=9031)
    ap.add_argument("--mode", default="ok", choices=("ok", "wrongkey", "unset", "silent", "garbled", "mute"))
    ap.add_argument("--door1", default="the pod bay doors")
    ap.add_argument("--door2", default="the workshop")
    args = ap.parse_args(argv)
    key = secrets.token_hex(32)
    write_config(args.config, config_lines(args.port, key, args.door1, args.door2))
    held = "" if args.mode == "unset" else secrets.token_hex(32) if args.mode == "wrongkey" else key
    try:
        serve(args.port, Gate(held), args.mode, say=lambda text: print(text, flush=True))
    except KeyboardInterrupt:
        pass
    return 0


if __name__ == "__main__":
    sys.exit(main())
