#!/usr/bin/env python3
"""Set up the door board: the ESP32 that presses your garage remote's buttons for HAL Zero.

    tools/door_setup.py                      # the board on USB, the Cardputer switched on
    tools/door_setup.py --port /dev/cu.usbserial-XXXX --target pi@cardputerzero.local
    tools/door_setup.py --test 1             # press button 1 now, over USB, to check the wiring
    tools/door_setup.py --wiring direct      # the buttons are wired straight to the pins (no optocouplers)

Setting up asks for your Wi-Fi network and what you call each door ("the pod bay doors"), then:
  1. makes a new key that only the board and HAL Zero will hold,
  2. gives the board the network and the key over USB (kept in its flash),
  3. writes the key, the board's address and the doors' names into HAL Zero's settings over SSH.
The Wi-Fi password is not shown as you type. The key is never shown, never saved on this
computer and never part of a command line. Running this again makes a new key for both.

Needs nothing beyond Python (macOS or Linux) and the SSH key login HAL Zero already uses.
"""
import argparse
import getpass
import importlib.util
import pathlib
import re
import secrets
import subprocess
import sys
import time

_spec = importlib.util.spec_from_file_location("friend_wifi", pathlib.Path(__file__).with_name("friend_wifi.py"))
friend_wifi = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(friend_wifi)

DOOR_HOST = "hal-door.local"
DOOR_PORT = 9001
SSH = ["ssh", "-o", "BatchMode=yes", "-o", "ConnectTimeout=8"]
# Runs on the Cardputer. CHECK: is HAL Zero's settings file there? WRITE: replace any earlier
# door settings in it with the lines on standard input. Every step must succeed before the file
# is swapped; otherwise the old file stays exactly as it was. (grep -v exits 1 when it selects
# no line: not an error.)
CHECK = '[ -f "$HOME/hal/config.txt" ] || exit 3'
WRITE = (
    'umask 077; f="$HOME/hal/config.txt"; '
    '[ -f "$f" ] || exit 3; '
    'f=$(readlink -f "$f" 2>/dev/null || echo "$f"); n="$f.new"; '
    '{ grep -v -E "^[[:space:]]*(door_host|door_port|door_key|door1|door2)[[:space:]]*=" "$f" > "$n" || [ $? -eq 1 ]; } '
    '&& cat >> "$n" '
    '&& [ "$(grep -c -E "^door_key=" "$n")" -eq 1 ] '
    '&& mv "$n" "$f" || { rm -f "$n"; exit 1; }'
)


def check_target(target: str) -> str:
    if not re.fullmatch(r"[A-Za-z0-9._-]+@[A-Za-z0-9.-]+", target) or target.startswith("-"):
        raise ValueError(f"--target wants user@host, e.g. pi@cardputerzero.local (got {target!r})")
    return target


def door_name(text: str) -> str:
    """What a door is called, tidied; "" for a button that isn't used. Raises ValueError for a
    name HAL Zero couldn't keep or couldn't hear."""
    name = " ".join(text.split())
    if not name:
        return ""
    if len(name) > 40 or not re.fullmatch(r"[A-Za-z0-9' -]+", name) or not re.search(r"[A-Za-z]", name):
        raise ValueError("A door's name is 1 to 40 letters, digits, spaces, hyphens and apostrophes, "
                         "e.g. the pod bay doors.")
    return name


def door_names(first: str, second: str) -> tuple[str, str]:
    one, two = door_name(first), door_name(second)
    if not one and not two:
        raise ValueError("At least one of the two buttons needs a door's name.")
    if one and one.lower() == two.lower():
        raise ValueError("The two doors need different names.")
    return one, two


def board_settings(ssid: str, password: str, key: str, press_ms: int = 0) -> str:
    """What the board keeps: the network and the key (and how long it holds a button, if not the usual)."""
    text = friend_wifi.settings_text(ssid, password) + f"door_key={key}\n"
    if press_ms:
        if not 200 <= press_ms <= 2000:
            raise ValueError("--press-ms is 200 to 2000 (thousandths of a second).")
        text += f"door_press_ms={press_ms}\n"
    if len(text) > friend_wifi.MAX_SETTINGS:
        raise ValueError("That is more than the board can keep.")
    return text


def zero_settings(host: str, port: int, key: str, names: tuple[str, str]) -> str:
    """What HAL Zero keeps (config.txt lines)."""
    text = f"door_host={host}\ndoor_port={port}\ndoor_key={key}\n"
    for n, name in enumerate(names, start=1):
        if name:
            text += f"door{n}={name}\n"
    return text


def parse_answer(line: str):
    """What the board says about itself ("HALCFG door 0.8.0 wifi=set ip=192.168.1.50 key=set presses=3"), or None."""
    words = line.strip().split(" ")
    if len(words) not in (7, 8) or words[0] != "HALCFG" or words[1] != "door":
        return None
    if words[3] not in ("wifi=set", "wifi=none") or not words[4].startswith("ip=") or words[5] not in ("key=set", "key=none"):
        return None
    # (A board flashed before the wiring could be told says nothing of it: it holds its pins at
    # 0 V between presses, which presses a button wired straight to one.)
    wiring = words[7][len("wiring="):] if len(words) == 8 and words[7] in ("wiring=opto", "wiring=direct") else ""
    if len(words) == 8 and not wiring:
        return None
    ip = words[4][3:]
    return {"version": words[2], "wifi": words[3] == "wifi=set", "ip": "" if ip == "-" else ip, "key": words[5] == "key=set",
            "wiring": wiring}


def find_board(port, say, clock=time.monotonic):
    who = friend_wifi.ask(port, "HALCFG?", parse_answer, 15, clock)  # (opening the port may restart it: give it time)
    if who is None:
        say("Nothing on that port answers as the door board. Is it flashed (pio run -e door -t upload)?")
    return who


def set_wiring(port, wiring: str, say=print, clock=time.monotonic) -> int:
    """Tell the board how its pins reach the buttons ("opto" or "direct"). Returns the exit code."""
    who = find_board(port, say, clock)
    if who is None:
        return 1
    if not who["wiring"]:
        say("This board's firmware is too old to be told its wiring, and it holds its pins at 0 V: with a button")
        say("wired straight to a pin, that button is being held down. Take those wires off and flash it again:")
        say("  ~/.platformio/penv/bin/pio run -e door -t upload")
        return 1
    port.write_line(f"HALDOOR WIRING {wiring}")
    for _ in range(12):
        if port.read_line(0.5) == f"HALDOOR WIRING {wiring}":
            say("The board now presses by pulling a pin to 0 V: for buttons wired straight to GPIO26 and GPIO27."
                if wiring == "direct" else
                "The board now presses by raising a pin to 3.3 V: for buttons behind optocouplers.")
            return 0
    say("The board didn't take that.")
    return 1


def test_press(port, button: int, say=print, clock=time.monotonic) -> int:
    """Press one button now, over USB. Returns the exit code."""
    if find_board(port, say, clock) is None:
        return 1
    port.write_line(f"HALDOOR TEST {button}")
    for _ in range(12):
        if port.read_line(0.5) == f"HALDOOR OK {button}":
            say(f"Button {button} was pressed. Did the remote's light come on, and the door move?")
            return 0
    say("The board didn't say it pressed.")
    return 1


SSH_TRIES = 4    # asks, when ssh couldn't connect at all
SSH_PAUSE = 3.0  # seconds between them
SSH_QUICK = 4.0  # a failure slower than this was a wait for an answer, not a name that didn't resolve


def run_ssh(target: str, script: str, text: str = "", run=subprocess.run, pause=time.sleep, clock=time.monotonic):
    """Run `script` on the Cardputer and give its exit code.

    ssh's own 255 means it never connected. When that comes back at once, the Cardputer's .local
    name didn't resolve this time (it sometimes takes a few asks while his Wi-Fi dozes), so it is
    asked again. A slow 255 is a Cardputer that isn't there: no point waiting three more times.
    Both scripts can safely run twice."""
    code = 255
    for attempt in range(SSH_TRIES):
        if attempt:
            pause(SSH_PAUSE)
        began = clock()
        code = run(SSH + [target, script], input=text.encode(), capture_output=True).returncode
        if code != 255 or clock() - began > SSH_QUICK:
            break
    return code


def configure(port, target: str, host: str = DOOR_HOST, press_ms: int = 0, read=input, read_password=getpass.getpass,
              say=print, ssh=run_ssh, clock=time.monotonic, new_key=lambda: secrets.token_hex(32)) -> int:
    """The whole set-up. Returns the exit code."""
    who = find_board(port, say, clock)
    if who is None:
        return 1
    state = f"joined to a network as {who['ip']}" if who["ip"] else "set up, not joined" if who["wifi"] else "not set up"
    say(f"Found the door board (firmware {who['version']}). Wi-Fi: {state}. Key: {'set' if who['key'] else 'none yet'}.")
    # Before anything is changed: can HAL Zero's settings be reached at all?
    reached = ssh(target, CHECK)
    if reached != 0:
        say(f"HAL Zero's settings file isn't on {target} yet: run tools/cardputer.sh deploy first." if reached == 3 else
            f"Couldn't reach {target} (is the Cardputer on, with key login set up?). Nothing was changed.")
        return 1
    try:
        ssid = read("Wi-Fi network name: ")
        password = read_password("Password (not shown as you type): ")
        say("What do you call each door? HAL Zero presses a button when you say open, close or press and that name.")
        names = door_names(read("Door on button 1 (e.g. the pod bay doors; Enter if not used): "),
                           read("Door on button 2 (Enter if not used): "))
        key = new_key()
        text = board_settings(ssid, password, key, press_ms)
    except ValueError as e:
        say(str(e))
        return 1
    port.write_line(friend_wifi.setup_line(text))
    answer = None
    for _ in range(20):
        line = port.read_line(0.5)
        if line in ("HALCFG OK", "HALCFG BAD"):
            answer = line
            break
    if answer != "HALCFG OK":
        say("The board didn't take the settings. Nothing was changed." if answer else "The board didn't answer.")
        return 1
    if ssh(target, WRITE, zero_settings(host, DOOR_PORT, key, names)) != 0:
        say(f"The board has its new key, but HAL Zero's settings on {target} couldn't be written, so the two "
            "don't match and the board will press for nobody. Run this again when the Cardputer is reachable.")
        return 1
    say("The board and HAL Zero now share a new key. Waiting for the board to join the network...")
    joined = friend_wifi.ask(port, "HALCFG?", lambda line: (parse_answer(line) or {}).get("ip") or None, 30, clock)
    if not joined:
        say("The board hasn't joined yet. If the name or password was mistyped, run this again; it keeps "
            "trying by itself otherwise (2.4 GHz networks only).")
        return 1
    said = " and ".join(f'"open {name}"' for name in names if name)
    say(f"The board has joined as {joined}; HAL Zero finds it as {host}. Restart HAL Zero, then say or type {said}.")
    return 0


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description="Set up the door board over USB, and HAL Zero's side over SSH.")
    ap.add_argument("--port", help="the board's USB serial port (found automatically when only one is plugged in)")
    ap.add_argument("--target", default="pi@cardputerzero.local", help="HAL Zero's Cardputer, as user@host")
    ap.add_argument("--host", default=DOOR_HOST, help="where HAL Zero finds the board (its name, or a fixed address)")
    ap.add_argument("--press-ms", type=int, default=0, help="how long the board holds a button (default 600)")
    ap.add_argument("--test", type=int, choices=(1, 2), help="press this button now, over USB, and change nothing")
    ap.add_argument("--wiring", choices=("opto", "direct"),
                    help="tell the board how its pins reach the buttons, and stop (or go on to --test): opto, through "
                         "optocouplers (as it starts out); direct, straight to the buttons of a remote powered from the board")
    args = ap.parse_args(argv)
    try:
        target = check_target(args.target)
        if not re.fullmatch(r"[A-Za-z0-9.-]{1,64}", args.host):
            raise ValueError("--host is a name or an address, e.g. hal-door.local")
    except ValueError as e:
        print(e)
        return 2
    path = args.port
    if not path:
        ports = friend_wifi.candidate_ports()
        if len(ports) != 1:
            print("Plug in the door board and nothing else, or name its port with --port:" if ports else
                  "No USB serial port found. Plug the board in with a data cable.")
            for p in ports:
                print(f"  {p}")
            return 1
        path = ports[0]
    try:
        port = friend_wifi.Port(path)
    except OSError as e:
        print(f"Couldn't open {path}: {e.strerror or e}")
        return 1
    try:
        if args.wiring:
            code = set_wiring(port, args.wiring)
            if code or not args.test:
                return code
        if args.test:
            return test_press(port, args.test)
        return configure(port, target, args.host, args.press_ms)
    except OSError as e:
        print(f"The port stopped working: {e.strerror or e}")
        return 1
    finally:
        port.close()


if __name__ == "__main__":
    sys.exit(main())
