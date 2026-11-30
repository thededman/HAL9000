"""tools/door_setup.py and tools/fake_door.py: what reaches the board and HAL Zero, that the key
and the password stay out of sight, and that the stand-in checks a proof as the firmware does."""
import importlib.util
import os
import pathlib
import tempfile
import unittest


def _load(name):
    spec = importlib.util.spec_from_file_location(name, pathlib.Path(__file__).with_name(name + ".py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


ds = _load("door_setup")
fd = _load("fake_door")

SECRET = "open-the-door-2001"
KEY = "ab" * 32
# The same key, number and answers as test/test_door/test_main.cpp: the two must never disagree.
REF_KEY = "".join(f"{b:02x}" for b in range(32))
REF_NONCE = "00112233445566778899aabbccddeeff"
REF_PROOF = {1: "c67dc3c86796bc506cb66a188630322626d09a11aac8134d269b5727178cb7bd",
             2: "869e815a681ab2875d0cae01de254aa2c1d20d2e7dfafefafb2ab861d1727579"}


class FakeBoard:
    """The door board at the other end of the cable: answers as the firmware does."""

    def __init__(self, takes=True, joins_after=2, silent=False, old=False):
        self.takes, self.joins_after, self.silent = takes, joins_after, silent
        self.old, self.wiring = old, "opto"  # old: flashed before its wiring could be told
        self.written, self.replies, self.wifi, self.key, self.asked_since_setup = [], [], False, False, 0

    def write_line(self, line):
        self.written.append(line)
        if self.silent:
            return
        if line == "HALCFG?":
            self.asked_since_setup += 1
            joined = self.wifi and self.asked_since_setup > self.joins_after
            self.replies.append("door board 0.8.0, wifi not set up, key not set")
            self.replies.append(f"HALCFG door 0.8.0 wifi={'set' if self.wifi else 'none'} "
                                f"ip={'192.168.1.50' if joined else '-'} key={'set' if self.key else 'none'} presses=0"
                                + ("" if self.old else f" wiring={self.wiring}"))
        elif line.startswith("HALDOOR WIRING ") and not self.old:
            self.wiring = line.split(" ")[2]
            self.replies.append(line)
        elif line.startswith("HALDOOR TEST "):
            self.replies.append("HALDOOR OK " + line[-1])
        elif line.startswith("HALCFG "):
            self.wifi = self.key = self.takes
            self.asked_since_setup = 0
            self.replies.append("HALCFG OK" if self.takes else "HALCFG BAD")

    def read_line(self, timeout):
        return self.replies.pop(0) if self.replies else None

    def settings(self):
        """The settings text the board was sent, decoded."""
        sent = [line for line in self.written if line.startswith("HALCFG ")]
        return bytes.fromhex(sent[-1][7:]).decode() if sent else ""


class Clock:
    """Time that moves a little every time it is looked at, so nothing really waits."""

    def __init__(self):
        self.t = 0.0

    def __call__(self):
        self.t += 0.3
        return self.t


class FakeSsh:
    def __init__(self, check=0, write=0):
        self.results, self.calls = {ds.CHECK: check, ds.WRITE: write}, []

    def __call__(self, target, script, text=""):
        self.calls.append((target, script, text))
        return self.results[script]


def run(board, ssh, answers=("HomeNet", "the pod bay doors", "Sam's workshop"), password=SECRET, **more):
    said, typed = [], list(answers)
    code = ds.configure(board, "pi@cardputerzero.local", read=lambda prompt: typed.pop(0),
                        read_password=lambda prompt: password, say=said.append, ssh=ssh, clock=Clock(),
                        new_key=lambda: KEY, **more)
    return code, "\n".join(said)


class Names(unittest.TestCase):
    def test_a_name_is_tidied_and_checked(self):
        self.assertEqual(ds.door_name("  the  pod bay doors "), "the pod bay doors")
        self.assertEqual(ds.door_name(""), "")
        self.assertEqual(ds.door_name("Sam's workshop"), "Sam's workshop")
        for bad in ("x" * 41, "door=1", "garage # mine", "1234", "café"):
            with self.assertRaises(ValueError):
                ds.door_name(bad)

    def test_one_name_at_least_and_two_that_differ(self):
        self.assertEqual(ds.door_names("the garage", ""), ("the garage", ""))
        self.assertEqual(ds.door_names("", "the garage"), ("", "the garage"))
        with self.assertRaises(ValueError):
            ds.door_names("", " ")
        with self.assertRaises(ValueError):
            ds.door_names("The Garage", "the garage")


class Settings(unittest.TestCase):
    def test_what_the_board_keeps(self):
        self.assertEqual(ds.board_settings("HomeNet", SECRET, KEY),
                         f"wifi_ssid=HomeNet\nwifi_password={SECRET}\ndoor_key={KEY}\n")
        self.assertTrue(ds.board_settings("HomeNet", SECRET, KEY, 900).endswith("door_press_ms=900\n"))
        with self.assertRaises(ValueError):
            ds.board_settings("HomeNet", SECRET, KEY, 5000)
        with self.assertRaises(ValueError):
            ds.board_settings("", SECRET, KEY)
        # The longest network name and password there can be still fit, with the key.
        ds.board_settings("n" * 32, "p" * 63, KEY, 2000)

    def test_what_hal_zero_keeps(self):
        self.assertEqual(ds.zero_settings("hal-door.local", 9001, KEY, ("the pod bay doors", "")),
                         f"door_host=hal-door.local\ndoor_port=9001\ndoor_key={KEY}\ndoor1=the pod bay doors\n")
        self.assertIn("door2=Sam's workshop\n", ds.zero_settings("hal-door.local", 9001, KEY, ("", "Sam's workshop")))

    def test_what_the_board_says_of_itself(self):
        got = ds.parse_answer("HALCFG door 0.8.0 wifi=set ip=192.168.1.50 key=set presses=3")
        self.assertEqual(got, {"version": "0.8.0", "wifi": True, "ip": "192.168.1.50", "key": True, "wiring": ""})
        self.assertEqual(ds.parse_answer("HALCFG door 0.8.0 wifi=none ip=- key=none presses=0")["ip"], "")
        for other in ("HALCFG nano 0.7.0 wifi=set ip=192.168.1.40", "HALCFG OK", "door: listening", ""):
            self.assertIsNone(ds.parse_answer(other))

    def test_the_target_is_checked(self):
        self.assertEqual(ds.check_target("pi@cardputerzero.local"), "pi@cardputerzero.local")
        for bad in ("-oProxyCommand=x@y", "pi@host; rm -rf /", "nohost"):
            with self.assertRaises(ValueError):
                ds.check_target(bad)


class SetUp(unittest.TestCase):
    def test_the_whole_set_up(self):
        board, ssh = FakeBoard(), FakeSsh()
        code, said = run(board, ssh)
        self.assertEqual(code, 0, said)
        self.assertEqual(board.settings(), f"wifi_ssid=HomeNet\nwifi_password={SECRET}\ndoor_key={KEY}\n")
        self.assertEqual([call[1] for call in ssh.calls], [ds.CHECK, ds.WRITE])
        self.assertEqual(ssh.calls[1][2], f"door_host=hal-door.local\ndoor_port=9001\ndoor_key={KEY}\n"
                                          "door1=the pod bay doors\ndoor2=Sam's workshop\n")
        self.assertIn("192.168.1.50", said)
        self.assertIn('"open the pod bay doors" and "open Sam\'s workshop"', said)

    def test_neither_the_key_nor_the_password_is_ever_shown(self):
        for board, ssh in ((FakeBoard(), FakeSsh()), (FakeBoard(takes=False), FakeSsh()), (FakeBoard(), FakeSsh(write=1)),
                           (FakeBoard(joins_after=10**6), FakeSsh())):
            _, said = run(board, ssh)
            self.assertNotIn(KEY, said)
            self.assertNotIn(SECRET, said)
            for target, script, _ in ssh.calls:  # ... nor part of a command line: only ever standard input
                self.assertNotIn(KEY, script)
                self.assertNotIn(KEY, target)

    def test_nothing_is_changed_when_the_cardputer_cant_be_reached(self):
        for check, word in ((255, "Couldn't reach"), (3, "tools/cardputer.sh deploy")):
            board, ssh = FakeBoard(), FakeSsh(check=check)
            code, said = run(board, ssh)
            self.assertEqual(code, 1)
            self.assertIn(word, said)
            self.assertEqual(board.settings(), "")  # the board was sent nothing
            self.assertEqual(len(ssh.calls), 1)

    def test_a_bad_name_or_password_changes_nothing(self):
        for answers, password in ((("HomeNet", "", ""), SECRET), (("HomeNet", "the garage", "the garage"), SECRET),
                                  (("HomeNet", "the garage", ""), "short")):
            board, ssh = FakeBoard(), FakeSsh()
            code, _ = run(board, ssh, answers=answers, password=password)
            self.assertEqual(code, 1)
            self.assertEqual(board.settings(), "")
            self.assertEqual([call[1] for call in ssh.calls], [ds.CHECK])

    def test_a_board_that_refuses_leaves_hal_zero_alone(self):
        board, ssh = FakeBoard(takes=False), FakeSsh()
        code, said = run(board, ssh)
        self.assertEqual(code, 1)
        self.assertIn("didn't take", said)
        self.assertEqual([call[1] for call in ssh.calls], [ds.CHECK])

    def test_a_failed_write_says_the_two_no_longer_match(self):
        code, said = run(FakeBoard(), FakeSsh(write=1))
        self.assertEqual(code, 1)
        self.assertIn("don't match", said)

    def test_no_board_on_the_port(self):
        code, said = run(FakeBoard(silent=True), FakeSsh())
        self.assertEqual(code, 1)
        self.assertIn("pio run -e door", said)

    def test_a_test_press_over_usb(self):
        board, said = FakeBoard(), []
        self.assertEqual(ds.test_press(board, 2, say=said.append, clock=Clock()), 0)
        self.assertIn("HALDOOR TEST 2", board.written)
        self.assertEqual(board.settings(), "")  # and nothing was changed

    def test_the_board_is_told_its_wiring(self):
        board, said = FakeBoard(), []
        self.assertEqual(ds.set_wiring(board, "direct", say=said.append, clock=Clock()), 0)
        self.assertEqual(board.wiring, "direct")
        self.assertIn("pulling a pin to 0 V", "\n".join(said))
        self.assertEqual(board.settings(), "")  # its Wi-Fi and key are not touched
        self.assertEqual(ds.set_wiring(board, "opto", say=said.append, clock=Clock()), 0)
        self.assertEqual(board.wiring, "opto")

    def test_an_old_board_is_not_told_but_its_danger_is(self):
        # Flashed before this: it holds its pins at 0 V, which presses a button wired straight to one.
        board, said = FakeBoard(old=True), []
        self.assertEqual(ds.set_wiring(board, "direct", say=said.append, clock=Clock()), 1)
        self.assertNotIn("HALDOOR WIRING direct", board.written)
        text = "\n".join(said)
        self.assertIn("Take those wires off", text)
        self.assertIn("pio run -e door -t upload", text)

    def test_what_a_board_that_knows_its_wiring_says(self):
        new = ds.parse_answer("HALCFG door 0.9.0 wifi=set ip=192.168.1.50 key=set presses=3 wiring=direct")
        self.assertEqual((new["wiring"], new["ip"], new["key"]), ("direct", "192.168.1.50", True))
        old = ds.parse_answer("HALCFG door 0.8.0 wifi=none ip=- key=none presses=0")
        self.assertEqual((old["wiring"], old["ip"], old["wifi"]), ("", "", False))
        for bad in ("HALCFG door 0.9.0 wifi=set ip=- key=set presses=0 wiring=relay",
                    "HALCFG door 0.9.0 wifi=set ip=- key=set presses=0 wiring=direct extra",
                    "HALCFG nano 0.9.0 wifi=set ip=- key=set presses=0"):
            self.assertIsNone(ds.parse_answer(bad), bad)


class Reaching(unittest.TestCase):
    """The Cardputer's .local name doesn't always resolve at the first ask."""

    class Ssh:
        def __init__(self, codes, took=0.1):
            self.codes, self.took, self.ran, self.paused, self.t = list(codes), took, [], [], 0.0

        def run(self, command, input=b"", capture_output=False):
            self.ran.append((command, input))
            self.t += self.took
            return type("Done", (), {"returncode": self.codes.pop(0)})()

        def ask(self, script=None, text=""):
            return ds.run_ssh("pi@cardputerzero.local", script or ds.CHECK, text, run=self.run,
                              pause=self.paused.append, clock=lambda: self.t)

    def test_a_name_that_resolves_at_the_third_ask_is_reached(self):
        ssh = self.Ssh([255, 255, 0])
        self.assertEqual(ssh.ask(ds.WRITE, "door_host=hal-door.local\n"), 0)
        self.assertEqual(len(ssh.ran), 3)
        self.assertEqual(ssh.paused, [ds.SSH_PAUSE, ds.SSH_PAUSE])
        for command, sent in ssh.ran:  # every ask is the same one, with the same lines
            self.assertEqual(command[-2:], ["pi@cardputerzero.local", ds.WRITE])
            self.assertEqual(sent, b"door_host=hal-door.local\n")

    def test_an_answer_from_the_cardputer_is_never_asked_twice(self):
        for code in (0, 1, 3):
            ssh = self.Ssh([code, 0])
            self.assertEqual(ssh.ask(), code)
            self.assertEqual((len(ssh.ran), ssh.paused), (1, []))

    def test_it_gives_up_after_a_few_asks(self):
        ssh = self.Ssh([255] * 10)
        self.assertEqual(ssh.ask(), 255)
        self.assertEqual(len(ssh.ran), ds.SSH_TRIES)

    def test_a_cardputer_that_takes_long_to_not_answer_is_not_asked_again(self):
        ssh = self.Ssh([255, 0], took=8.0)  # the name resolved; nothing answered until the time ran out
        self.assertEqual(ssh.ask(), 255)
        self.assertEqual((len(ssh.ran), ssh.paused), (1, []))


class StandIn(unittest.TestCase):
    def test_the_proof_matches_the_firmwares(self):
        for button, want in REF_PROOF.items():
            self.assertEqual(fd.proof(REF_KEY, REF_NONCE, button), want)

    def gate(self):
        gate = fd.Gate(REF_KEY)
        self.assertEqual(gate.greet(bytes.fromhex(REF_NONCE), 100.0), "NONCE " + REF_NONCE)
        return gate

    def test_a_good_proof_presses_once(self):
        gate = self.gate()
        line = f"PRESS 1 {REF_PROOF[1]}"
        self.assertEqual(gate.on_line(line, 101.0), (1, "OK 1"))
        self.assertEqual(gate.on_line(line, 102.0), (0, "NO stale"))  # the number has been used

    def test_refusals(self):
        self.assertEqual(self.gate().on_line(f"PRESS 2 {REF_PROOF[1]}", 101.0), (0, "NO key"))  # a proof for the other button
        self.assertEqual(self.gate().on_line(f"PRESS 1 {REF_PROOF[1]}", 111.0), (0, "NO stale"))  # too late
        self.assertEqual(self.gate().on_line("open sesame", 101.0), (0, "NO what"))
        self.assertEqual(fd.Gate("").on_line(f"PRESS 1 {REF_PROOF[1]}", 101.0), (0, "NO unset"))

    def test_a_rest_between_presses_and_a_lock_after_five_wrong(self):
        gate = fd.Gate(REF_KEY)
        gate.greet(bytes.fromhex(REF_NONCE), 0.0)
        self.assertEqual(gate.on_line(f"PRESS 1 {REF_PROOF[1]}", 0.5), (1, "OK 1"))
        gate.greet(bytes.fromhex(REF_NONCE), 1.0)
        self.assertEqual(gate.on_line(f"PRESS 2 {REF_PROOF[2]}", 1.5), (0, "NO busy"))
        for n in range(5):
            gate.greet(bytes.fromhex(REF_NONCE), 10.0 + n)
            self.assertEqual(gate.on_line("PRESS 1 " + "0" * 64, 10.0 + n), (0, "NO key"))
        gate.greet(bytes.fromhex(REF_NONCE), 20.0)
        self.assertEqual(gate.on_line(f"PRESS 1 {REF_PROOF[1]}", 20.5), (0, "NO locked"))
        gate.greet(bytes.fromhex(REF_NONCE), 80.0)
        self.assertEqual(gate.on_line(f"PRESS 1 {REF_PROOF[1]}", 80.5), (1, "OK 1"))

    def test_its_settings_go_into_a_scratch_file_and_replace_older_ones(self):
        with tempfile.TemporaryDirectory() as root:
            path = os.path.join(root, "config.txt")
            with open(path, "w") as f:
                f.write("brain=on\ndoor_key=old\n door1 = the old door\nlink=on\n")
            fd.write_config(path, fd.config_lines(9031, KEY, "the pod bay doors", ""))
            with open(path) as f:
                text = f.read()
            self.assertEqual(text, f"brain=on\nlink=on\ndoor_host=127.0.0.1\ndoor_port=9031\ndoor_key={KEY}\ndoor1=the pod bay doors\n")
            self.assertEqual(os.stat(path).st_mode & 0o777, 0o600)


if __name__ == "__main__":
    unittest.main()
