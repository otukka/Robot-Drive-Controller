"""End-to-end test without hardware: drive-controller-fake (the controller on a
simulated motor board and servo) driven by tools/drivectl.py over real UDP on
loopback. Tests the network path, the lockout rules and the exit path of the
real binary.

Run: DRIVE_CONTROLLER_FAKE=build/host/bin/drive-controller-fake \\
     python3 -B -m unittest discover -s tests/e2e   (CTest does this)
"""

import json
import os
import pathlib
import signal
import socket
import subprocess
import sys
import tempfile
import time
import unittest

REPO = pathlib.Path(__file__).resolve().parents[2]
DRIVECTL = REPO / "tools" / "drivectl.py"
BINARY = os.environ.get(
    "DRIVE_CONTROLLER_FAKE", str(REPO / "build" / "host" / "bin" / "drive-controller-fake")
)

# A short command timeout keeps the test quick: each drivectl run has a new
# source port, so it waits out the previous run's session.
TIMEOUT_MS = 100
SESSION_GAP = 2 * TIMEOUT_MS / 1000.0

STARTUP = "STARTUP"
SAFE_STATE = "SAFE_STATE"


def free_udp_port():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def reasons(record):
    return [f for f in record["flags"] if f not in (SAFE_STATE, "LIMITED")]


@unittest.skipUnless(os.path.exists(BINARY), f"{BINARY} not built (DRIVE_FAKE_HAL=ON)")
class FakeHalTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.port = free_udp_port()
        self.config = pathlib.Path(self.tmp.name) / "drive-controller.yaml"
        self.config.write_text(
            f"network:\n  port: {self.port}\n  command_timeout_ms: {TIMEOUT_MS}\n",
            encoding="utf-8",
        )
        self.proc = self.start_controller(self.config)
        deadline = time.monotonic() + 5.0
        while True:
            rc, _ = self.drivectl("ping", "-c", "1", "--wait", "0.2")
            if rc == 0:
                break
            if self.proc.poll() is not None or time.monotonic() > deadline:
                self.fail("controller didn't answer PING: " + self.stop_controller()[1])

    def tearDown(self):
        if self.proc.poll() is None:
            self.proc.kill()
            self.proc.communicate()
        self.tmp.cleanup()

    def start_controller(self, config):
        return subprocess.Popen(
            [BINARY, "--config", str(config), "--verbose"],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
            text=True,
        )

    def stop_controller(self):
        """SIGTERM; returns (exit status, stderr)."""
        if self.proc.poll() is None:
            self.proc.send_signal(signal.SIGTERM)
        _, err = self.proc.communicate(timeout=5)
        return self.proc.returncode, err

    def drivectl_args(self, *args):
        return [
            sys.executable,
            "-B",
            str(DRIVECTL),
            "--host",
            "127.0.0.1",
            "--port",
            str(self.port),
            "--json",
            *args,
        ]

    def drivectl(self, *args):
        """Runs drivectl; returns (exit status, list of JSON records)."""
        r = subprocess.run(self.drivectl_args(*args), capture_output=True, text=True, timeout=30)
        return r.returncode, [json.loads(line) for line in r.stdout.splitlines() if line]

    def ping(self):
        rc, records = self.drivectl("ping", "-c", "1", "--wait", "0.2")
        self.assertEqual(rc, 0)
        return [r for r in records if r["type"] == "pong"][-1]

    def reset(self):
        rc, records = self.drivectl("reset")
        self.assertEqual(rc, 0, records)
        time.sleep(SESSION_GAP)

    def test_starts_locked_out_and_ignores_drive(self):
        pong = self.ping()
        self.assertEqual(pong["flags"], [STARTUP, SAFE_STATE])
        self.assertEqual(pong["lockout_id"], 1)
        rc, records = self.drivectl("drive", "300", "0", "--duration", "0.5")
        self.assertEqual(rc, 0)
        feedback = [r for r in records if r["type"] == "feedback"]
        self.assertGreater(len(feedback), 5)
        for f in feedback:
            self.assertEqual(f["flags"], [STARTUP, SAFE_STATE])
            self.assertEqual((f["speed_left_mm_s"], f["speed_right_mm_s"]), (0, 0))

    def test_reset_then_drive_and_stop(self):
        self.reset()
        rc, records = self.drivectl("drive", "300", "200", "--duration", "1")
        self.assertEqual(rc, 0)
        feedback = [r for r in records if r["type"] == "feedback"]
        driving = [f for f in feedback if SAFE_STATE not in f["flags"]]
        self.assertGreater(len(driving), 10)
        self.assertTrue(all(reasons(f) == [] for f in feedback))
        # Up to speed after the 0.3 s ramp; in a left turn the left wheel is
        # slower. 300 mm/s is 19 whole pulses per 10 ms: 294 mm/s.
        top = max(driving, key=lambda f: f["speed_left_mm_s"] + f["speed_right_mm_s"])
        mean = (top["speed_left_mm_s"] + top["speed_right_mm_s"]) / 2
        self.assertTrue(250 <= mean <= 330, top)
        self.assertLess(top["speed_left_mm_s"], top["speed_right_mm_s"])
        self.assertGreater(feedback[-1]["encoder_left"], 0)
        self.assertGreater(feedback[-1]["encoder_right"], 0)
        # The STOPs at the end: safe state, not locked out.
        self.assertEqual(feedback[-1]["flags"], [SAFE_STATE])
        summary = records[-1]
        self.assertEqual(summary["type"], "summary")
        self.assertEqual(summary["lost"], 0)

    def test_timeout_locks_out_until_reset(self):
        self.reset()
        rc, _ = self.drivectl("-q", "drive", "200", "0", "--duration", "0.3", "--no-stop")
        self.assertEqual(rc, 0)
        time.sleep(SESSION_GAP)
        pong = self.ping()
        self.assertEqual(pong["flags"], ["TIMEOUT", SAFE_STATE])
        self.assertEqual(pong["lockout_id"], 2)
        self.reset()
        self.assertEqual(self.ping()["flags"], [SAFE_STATE])

    def test_estop_from_a_second_client_while_driving(self):
        self.reset()
        driver = subprocess.Popen(
            self.drivectl_args("drive", "300", "0", "--duration", "1.5"),
            stdout=subprocess.PIPE,
            text=True,
        )
        time.sleep(0.6)
        rc, records = self.drivectl("estop")
        self.assertEqual(rc, 0, records)
        estop = [r for r in records if r["type"] == "estop"][-1]
        self.assertTrue(estop["ok"])
        out, _ = driver.communicate(timeout=10)
        feedback = [json.loads(line) for line in out.splitlines() if line]
        feedback = [r for r in feedback if r["type"] == "feedback"]
        self.assertTrue(any(SAFE_STATE not in f["flags"] for f in feedback))  # drove first
        self.assertEqual(reasons(feedback[-1]), ["ESTOP"])
        self.assertEqual((feedback[-1]["speed_left_mm_s"],
                         feedback[-1]["speed_right_mm_s"]), (0, 0))
        self.reset()
        self.assertEqual(self.ping()["flags"], [SAFE_STATE])

    def test_malformed_packets_are_dropped_and_counted(self):
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            for data in (b"", b"RD", b"XX\x01\x03\x00\x00", b"RD\x09\x03\x00\x00", b"R" * 200):
                s.sendto(data, ("127.0.0.1", self.port))
        self.assertEqual(self.ping()["flags"], [STARTUP, SAFE_STATE])
        rc, err = self.stop_controller()
        self.assertEqual(rc, 0)
        self.assertIn("dropped 5:", err)

    def test_sigterm_leaves_the_safe_state(self):
        self.reset()
        driver = subprocess.Popen(
            self.drivectl_args("-q", "drive", "300", "300", "--duration", "1.5"),
            stdout=subprocess.DEVNULL,
        )
        time.sleep(0.6)
        rc, err = self.stop_controller()
        driver.wait(timeout=10)
        self.assertEqual(rc, 0, err)
        self.assertIn("signal 15", err)
        self.assertIn("safe state: motors stopped, steering centred", err)
        motor_lines = [line for line in err.splitlines() if "sim: motor speeds" in line]
        self.assertTrue(any("M3 0," not in line for line in motor_lines))  # it drove
        self.assertTrue(motor_lines[-1].endswith("M1 0, M2 0, M3 0, M4 0"), motor_lines[-1])
        servo_lines = [line for line in err.splitlines() if "sim: servo pulse" in line]
        self.assertTrue(servo_lines[-1].endswith("1500 us"), servo_lines[-1])

    def test_second_instance_exits_without_touching_outputs(self):
        second = self.start_controller(self.config)
        _, err = second.communicate(timeout=5)
        self.assertEqual(second.returncode, 1)
        self.assertIn("can't bind UDP port", err)
        self.assertNotIn("sim:", err)

    def test_bad_config_exits_before_touching_outputs(self):
        bad = pathlib.Path(self.tmp.name) / "bad.yaml"
        bad.write_text("network:\n  prot: 5005\n", encoding="utf-8")
        proc = self.start_controller(bad)
        _, err = proc.communicate(timeout=5)
        self.assertEqual(proc.returncode, 2)
        self.assertIn("unknown setting 'network.prot'", err)
        self.assertNotIn("sim:", err)
        missing = pathlib.Path(self.tmp.name) / "missing.yaml"
        proc = self.start_controller(missing)
        _, err = proc.communicate(timeout=5)
        self.assertEqual(proc.returncode, 2)


if __name__ == "__main__":
    unittest.main()
