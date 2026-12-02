"""Unit tests for tools/drivectl.py: codec, golden bytes against
docs/protocol.md, and the CLI against a fake controller on loopback.

Run: python3 -B -m unittest discover -s tests/tools   (CTest does this)
"""

import contextlib
import io
import json
import pathlib
import socket
import sys
import threading
import time
import unittest

REPO = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "tools"))

import drivectl as d  # noqa: E402

# The examples in docs/protocol.md, "Examples". The C++ test
# (tests/unit/test_protocol_codec.cpp) checks the same bytes.
GOLDEN = [
    (d.Drive(258, 500, -200), "52 44 01 01 02 01 f4 01 38 ff"),
    (d.Stop(259), "52 44 01 02 03 01"),
    (d.Ping(260), "52 44 01 03 04 01"),
    (d.Estop(261), "52 44 01 04 05 01"),
    (d.Reset(262, 4), "52 44 01 05 06 01 04 00"),
    (
        d.Feedback(7, 123456, 1000, -1000, 498, 502, 4222, 0x0200, 3, 258),
        "52 44 01 81 07 00 40 e2 01 00 e8 03 00 00 18 fc ff ff f2 01 f6 01 7e 10 00 02 03 00 02 01",
    ),
    (d.Pong(8, 260, 123500, 0x0110, 4), "52 44 01 82 08 00 04 01 6c e2 01 00 10 01 04 00"),
]


class CodecTest(unittest.TestCase):
    def test_golden_bytes(self):
        for msg, hex_bytes in GOLDEN:
            with self.subTest(msg=msg):
                self.assertEqual(d.encode(msg), bytes.fromhex(hex_bytes))
                self.assertEqual(d.decode(bytes.fromhex(hex_bytes)), msg)

    def test_golden_bytes_are_in_protocol_md(self):
        doc = (REPO / "docs" / "protocol.md").read_text(encoding="utf-8")
        for msg, hex_bytes in GOLDEN:
            with self.subTest(msg=msg):
                self.assertTrue(hex_bytes in doc, f"'{hex_bytes}' not in docs/protocol.md")

    def test_sizes(self):
        self.assertEqual(d.message_size(d.DRIVE), 10)
        self.assertEqual(d.message_size(d.STOP), 6)
        self.assertEqual(d.message_size(d.PING), 6)
        self.assertEqual(d.message_size(d.ESTOP), 6)
        self.assertEqual(d.message_size(d.RESET), 8)
        self.assertEqual(d.message_size(d.FEEDBACK), 30)
        self.assertEqual(d.message_size(d.PONG), 16)
        self.assertEqual(d.message_size(0x7F), 0)

    def test_round_trip_limits(self):
        for msg in [
            d.Drive(65535, d.INT16_MAX, d.INT16_MIN),
            d.Drive(0, d.INT16_MIN, d.INT16_MAX),
            d.Feedback(1, 0xFFFFFFFF, -(1 << 31), (1 << 31) - 1, -1, 1, 65535, 0xFFFF, 7, 0x8000),
            d.Pong(0, 65535, 0, 0xFFFF, 65535),
            d.Reset(5, 0xFFFF),
            d.Estop(65535),
        ]:
            with self.subTest(msg=msg):
                self.assertEqual(d.decode(d.encode(msg)), msg)

    def assertReason(self, data, reason):
        with self.assertRaises(d.ProtocolError) as ctx:
            d.decode(data)
        self.assertEqual(ctx.exception.reason, reason)

    def test_malformed(self):
        drive = bytes.fromhex(GOLDEN[0][1])
        self.assertReason(b"", "too_short")
        self.assertReason(drive[:5], "too_short")
        self.assertReason(drive[:6], "bad_length")
        self.assertReason(drive[:-1], "bad_length")
        self.assertReason(drive + b"\x00", "bad_length")
        self.assertReason(b"rD" + drive[2:], "bad_magic")
        self.assertReason(drive[:2] + b"\x02" + drive[3:], "bad_version")
        self.assertReason(drive[:3] + b"\x7f" + drive[4:], "unknown_type")
        self.assertReason(drive[:3] + b"\x06" + drive[4:], "unknown_type")
        self.assertReason(bytes.fromhex(GOLDEN[3][1]) + b"\x00\x00", "bad_length")  # ESTOP
        self.assertReason(bytes.fromhex(GOLDEN[4][1])[:-1], "bad_length")  # RESET
        # Check order: magic first, then version, type, length.
        self.assertReason(b"XX\x09\xee\x00\x00\x00", "bad_magic")
        self.assertReason(b"RD\x09\xee\x00\x00\x00", "bad_version")
        self.assertReason(b"RD\x01\xee\x00\x00\x00", "unknown_type")
        self.assertReason(b"RD\x01\x01\x00\x00\x00", "bad_length")

    def test_flag_names(self):
        self.assertEqual(d.flag_names(0), [])
        self.assertEqual(d.flag_names(0x0101), ["TIMEOUT", "SAFE_STATE"])
        self.assertEqual(d.flag_names(0x0202), ["NO_MOTOR_POWER", "LIMITED"])
        self.assertEqual(d.flag_names(0x0030), ["ESTOP", "STARTUP"])
        self.assertEqual(d.flag_names(0x8004), ["MOTOR_DRIVER_ERROR", "0x8000"])

    def test_locked_out(self):
        for bit in (0x01, 0x02, 0x04, 0x08, 0x10, 0x20):
            self.assertTrue(d.is_locked_out(bit | 0x0100))
        self.assertFalse(d.is_locked_out(0))
        self.assertFalse(d.is_locked_out(0x0300))  # state flags only

    def test_seq_arithmetic(self):
        self.assertTrue(d.seq_newer(1, 0))
        self.assertTrue(d.seq_newer(0, 65535))
        self.assertFalse(d.seq_newer(0, 0))
        self.assertFalse(d.seq_newer(65535, 0))
        self.assertFalse(d.seq_newer(32768, 0))
        self.assertEqual(d.seq_lost(10, 11), 0)
        self.assertEqual(d.seq_lost(10, 13), 2)
        self.assertEqual(d.seq_lost(65534, 1), 2)
        self.assertEqual(d.seq_lost(10, 9), 0)
        self.assertEqual(d.seq_lost(10, 10), 0)


SAFE_STATE = 0x0100
STARTUP = 0x0020


class FakeController:
    """Answers on loopback like the controller would, with the lockout rules of
    docs/protocol.md: PONG for PING, one FEEDBACK per DRIVE or STOP, and an
    immediate FEEDBACK for ESTOP and RESET. Records what it receives.

    locked_out: start with the STARTUP lockout reason, as the real controller does.
    stuck: lockout reasons a RESET can't clear (a fault that persists).
    """

    def __init__(self, drop_every=0, locked_out=False, stuck=0):
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.bind(("127.0.0.1", 0))
        self.sock.settimeout(0.05)
        self.port = self.sock.getsockname()[1]
        self.received = []
        self.seq = 0
        self.drop_every = drop_every  # skip every Nth reply seq (simulated loss)
        self.reasons = (STARTUP if locked_out else 0) | stuck
        self.stuck = stuck
        self.lockout_id = 1 if self.reasons else 0
        self.driving = False
        self.running = True
        self.thread = threading.Thread(target=self._run, daemon=True)

    def __enter__(self):
        self.thread.start()
        return self

    def __exit__(self, *exc):
        self.running = False
        self.thread.join()
        self.sock.close()

    def _lock_out(self, reason):
        self.reasons |= reason
        self.lockout_id = (self.lockout_id + 1) & 0xFFFF
        self.driving = False

    def _status(self):
        return self.reasons | (0 if self.driving else SAFE_STATE)

    def _reply(self, msg, addr):
        self.sock.sendto(d.encode(msg), addr)
        self.seq = (self.seq + 1) & 0xFFFF
        if self.drop_every and self.seq % self.drop_every == 0:
            self.seq = (self.seq + 1) & 0xFFFF

    def _feedback(self, last_rx_seq, addr):
        speed = 300 if self.driving else 0
        feedback = d.Feedback(
            self.seq, 1000, 0, 0, speed, speed, 4222, self._status(), self.lockout_id, last_rx_seq
        )
        self._reply(feedback, addr)

    def _run(self):
        while self.running:
            try:
                data, addr = self.sock.recvfrom(2048)
            except socket.timeout:
                continue
            msg = d.decode(data)
            self.received.append(msg)
            if isinstance(msg, d.Ping):
                pong = d.Pong(self.seq, msg.seq, 1000, self._status(), self.lockout_id)
                self._reply(pong, addr)
            elif isinstance(msg, d.Estop):
                self._lock_out(d.FLAG_ESTOP)
                self._feedback(msg.seq, addr)
            elif isinstance(msg, d.Reset):
                if msg.lockout_id == self.lockout_id:
                    self.reasons &= self.stuck
                self._feedback(msg.seq, addr)
            else:
                self.driving = isinstance(msg, d.Drive) and not self.reasons
                self._feedback(msg.seq, addr)


def wait_until(condition, timeout=1.0):
    """Polls condition() until it is true or timeout seconds pass."""
    deadline = time.monotonic() + timeout
    while not condition() and time.monotonic() < deadline:
        time.sleep(0.005)
    return condition()


def run_cli(*argv):
    out = io.StringIO()
    err = io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        status = d.main(list(argv))
    lines = [json.loads(line) for line in out.getvalue().splitlines() if line.startswith("{")]
    return status, lines, out.getvalue() + err.getvalue()


class CliTest(unittest.TestCase):
    def test_ping(self):
        with FakeController() as fake:
            status, lines, _ = run_cli(
                "--host", "127.0.0.1", "--port", str(fake.port), "--json",
                "ping", "--count", "3", "--rate", "50", "--wait", "0.2",
            )  # fmt: skip
        self.assertEqual(status, 0)
        pongs = [r for r in lines if r["type"] == "pong"]
        self.assertEqual([p["ping_seq"] for p in pongs], [0, 1, 2])
        self.assertTrue(all(p["rtt_ms"] is not None and p["rtt_ms"] >= 0 for p in pongs))
        self.assertEqual(lines[-1]["type"], "summary")
        self.assertEqual(lines[-1]["sent"], 3)
        self.assertEqual(lines[-1]["pongs"], 3)
        self.assertIn("rtt_ms", lines[-1])

    def test_drive_streams_then_stops(self):
        with FakeController() as fake:
            status, lines, _ = run_cli(
                "--host", "127.0.0.1", "--port", str(fake.port), "--json",
                "--seq-start", "65533",
                "drive", "300", "-100", "--rate", "50", "--duration", "0.1",
            )  # fmt: skip
            received = list(fake.received)
        self.assertEqual(status, 0)
        drives = [m for m in received if isinstance(m, d.Drive)]
        stops = [m for m in received if isinstance(m, d.Stop)]
        self.assertEqual(len(drives), 5)
        self.assertEqual(len(stops), d.STOP_BURST)
        self.assertTrue(all(m.speed_mm_s == 300 and m.steering_mrad == -100 for m in drives))
        # One seq counter for all packets, wrapping at 65535.
        self.assertEqual([m.seq for m in received], [65533, 65534, 65535, 0, 1, 2, 3, 4])
        feedback = [r for r in lines if r["type"] == "feedback"]
        self.assertGreaterEqual(len(feedback), 1)
        self.assertIn(300, [r["speed_left_mm_s"] for r in feedback])
        self.assertEqual(feedback[-1]["flags"], ["SAFE_STATE"])
        self.assertEqual(lines[-1]["sent"], 8)
        self.assertEqual(lines[-1]["lost"], 0)

    def test_drive_no_stop(self):
        with FakeController() as fake:
            status, _, _ = run_cli(
                "--host", "127.0.0.1", "--port", str(fake.port), "--quiet",
                "drive", "100", "0", "--rate", "50", "--duration", "0.06", "--no-stop",
            )  # fmt: skip
            received = list(fake.received)
        self.assertEqual(status, 0)
        self.assertEqual(len(received), 3)
        self.assertTrue(all(isinstance(m, d.Drive) for m in received))

    def test_stop_and_lost_feedback(self):
        # The fake skips every 3rd reply seq, as if those packets were lost.
        with FakeController(drop_every=3) as fake:
            status, lines, _ = run_cli(
                "--host", "127.0.0.1", "--port", str(fake.port), "--json",
                "stop", "--rate", "100", "--duration", "0.1",
            )  # fmt: skip
            received = list(fake.received)
        self.assertEqual(status, 0)
        self.assertEqual(len(received), 10)
        self.assertTrue(all(isinstance(m, d.Stop) for m in received))
        summary = lines[-1]
        self.assertEqual(summary["received"], 10)
        self.assertEqual(summary["lost"], 4)  # reply seqs 0 1 2 4 5 7 8 10 11 13

    def test_ping_without_controller_fails(self):
        with FakeController() as fake:
            port = fake.port  # closed when the context ends
        status, _, text = run_cli(
            "--host", "127.0.0.1", "--port", str(port),
            "ping", "--count", "1", "--rate", "20", "--wait", "0.1",
        )  # fmt: skip
        self.assertEqual(status, 1)
        self.assertIn("sent 1", text)

    def test_reset_clears_the_lockout(self):
        with FakeController(locked_out=True) as fake:
            status, lines, _ = run_cli("--host", "127.0.0.1", "--port", str(fake.port), "--json",
                                       "reset")  # fmt: skip
            received = list(fake.received)
            self.assertEqual(fake.reasons, 0)
        self.assertEqual(status, 0)
        # PING for the lockout_id, then RESET with it.
        self.assertIsInstance(received[0], d.Ping)
        self.assertEqual(received[1], d.Reset(1, 1))
        events = [r for r in lines if r["type"] == "reset"]
        self.assertEqual(events[-1]["ok"], True)
        self.assertEqual(lines[-1]["last_flags"], ["SAFE_STATE"])

    def test_reset_when_not_locked_out(self):
        with FakeController() as fake:
            status, lines, _ = run_cli("--host", "127.0.0.1", "--port", str(fake.port), "--json",
                                       "reset")  # fmt: skip
            received = list(fake.received)
        self.assertEqual(status, 0)
        self.assertEqual(len(received), 1)  # just the PING
        self.assertEqual([r["ok"] for r in lines if r["type"] == "reset"], [True])

    def test_reset_fails_on_a_persistent_fault(self):
        with FakeController(locked_out=True, stuck=0x0004) as fake:
            status, lines, _ = run_cli("--host", "127.0.0.1", "--port", str(fake.port), "--json",
                                       "reset")  # fmt: skip
            resets = [m for m in fake.received if isinstance(m, d.Reset)]
        self.assertEqual(status, 1)
        self.assertEqual(len(resets), d.RESET_ATTEMPTS)
        event = [r for r in lines if r["type"] == "reset"][-1]
        self.assertFalse(event["ok"])
        self.assertEqual(event["flags"], ["MOTOR_DRIVER_ERROR"])

    def test_estop_then_reset(self):
        with FakeController() as fake:
            port = str(fake.port)
            status, lines, _ = run_cli("--host", "127.0.0.1", "--port", port, "--json", "estop")
            self.assertEqual(status, 0)
            # estop returns on the first confirmation; the rest may still be in flight.
            self.assertTrue(wait_until(lambda: fake.lockout_id == d.ESTOP_BURST))
            estops = [m for m in fake.received if isinstance(m, d.Estop)]
            self.assertEqual(len(estops), d.ESTOP_BURST)  # every ESTOP is a new lockout event
            event = [r for r in lines if r["type"] == "estop"][-1]
            self.assertTrue(event["ok"])
            self.assertIn("ESTOP", lines[-1]["last_flags"])

            status, _, _ = run_cli("--host", "127.0.0.1", "--port", port, "reset")
            self.assertEqual(status, 0)
            self.assertEqual(fake.reasons, 0)
            self.assertEqual([m for m in fake.received if isinstance(m, d.Reset)][-1].lockout_id, 3)

    def test_estop_without_controller_fails(self):
        with FakeController() as fake:
            port = fake.port
        status, _, _ = run_cli("--host", "127.0.0.1", "--port", str(port), "estop")
        self.assertEqual(status, 1)

    def test_drive_on_a_locked_out_controller(self):
        # Without --reset the DRIVEs are ignored and drivectl says why.
        with FakeController(locked_out=True) as fake:
            port = str(fake.port)
            status, lines, text = run_cli("--host", "127.0.0.1", "--port", port, "--quiet",
                                          "drive", "300", "0", "--rate", "50",
                                          "--duration", "0.06")  # fmt: skip
            self.assertEqual(status, 0)
            self.assertIn("locked out", text)
            self.assertTrue(fake.reasons)

            # With --reset it clears the lockout first, then drives.
            status, lines, _ = run_cli("--host", "127.0.0.1", "--port", port, "--json",
                                       "drive", "300", "0", "--rate", "50",
                                       "--duration", "0.06", "--reset")  # fmt: skip
        self.assertEqual(status, 0)
        feedback = [r for r in lines if r["type"] == "feedback"]
        self.assertIn(300, [r["speed_left_mm_s"] for r in feedback])

    def test_rejects_out_of_range_values(self):
        with contextlib.redirect_stderr(io.StringIO()):
            with self.assertRaises(SystemExit) as ctx:
                d.main(["--host", "127.0.0.1", "drive", "40000", "0"])
        self.assertEqual(ctx.exception.code, 2)

    def test_default_host_from_environment(self):
        saved = {k: d.os.environ.pop(k, None) for k in ("DRIVE_HOST", "DRIVE_BOARD")}
        try:
            self.assertIsNone(d.default_host())
            d.os.environ["DRIVE_BOARD"] = "root@192.168.0.229"
            self.assertEqual(d.default_host(), "192.168.0.229")
            d.os.environ["DRIVE_HOST"] = "robot.local"
            self.assertEqual(d.default_host(), "robot.local")
        finally:
            for key, value in saved.items():
                d.os.environ.pop(key, None)
                if value is not None:
                    d.os.environ[key] = value


if __name__ == "__main__":
    unittest.main()
