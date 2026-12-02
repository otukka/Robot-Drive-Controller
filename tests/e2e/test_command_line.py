"""drive-controller's command-line options, checked on drive-controller-fake
(same main.cpp). Every case exits before the config is loaded, so nothing is
opened or bound.

Run: DRIVE_CONTROLLER_FAKE=build/host/bin/drive-controller-fake \\
     python3 -B -m unittest discover -s tests/e2e   (CTest does this)
"""

import os
import pathlib
import subprocess
import unittest

REPO = pathlib.Path(__file__).resolve().parents[2]
BINARY = os.environ.get(
    "DRIVE_CONTROLLER_FAKE", str(REPO / "build" / "host" / "bin" / "drive-controller-fake")
)

EXIT_OK = 0
EXIT_USAGE = 2


def run(*args):
    """Runs the binary; returns (exit status, stdout, stderr)."""
    r = subprocess.run([BINARY, *args], capture_output=True, text=True, timeout=10)
    return r.returncode, r.stdout, r.stderr


@unittest.skipUnless(os.path.exists(BINARY), f"{BINARY} not built (DRIVE_FAKE_HAL=ON)")
class CommandLineTest(unittest.TestCase):
    def assert_usage(self, text):
        self.assertIn("Usage:", text)
        for option in ("--config FILE", "/etc/drive-controller.yaml", "--verbose",
                       "--version", "--help"):
            self.assertIn(option, text)

    def assert_usage_error(self, args, reason):
        rc, out, err = run(*args)
        self.assertEqual(rc, EXIT_USAGE)
        self.assertEqual(out, "")
        self.assertTrue(err.startswith(f"drive-controller: {reason}\n"), err)
        self.assert_usage(err)

    def test_help(self):
        for flag in ("-h", "--help"):
            rc, out, err = run(flag)
            self.assertEqual(rc, EXIT_OK)
            self.assertEqual(err, "")
            self.assert_usage(out)

    def test_version(self):
        rc, out, _ = run("--version")
        self.assertEqual(rc, EXIT_OK)
        self.assertTrue(out.startswith("drive-controller "), out)

    def test_help_after_config_and_verbose(self):
        for args in (["--config", "a.yaml", "-v"], ["--config=b.yaml"], ["-c", "c.yaml"]):
            rc, out, _ = run(*args, "--help")
            self.assertEqual(rc, EXIT_OK, args)
            self.assert_usage(out)

    def test_unknown_option(self):
        self.assert_usage_error(["--port"], "Option 'port' does not exist")

    def test_missing_value(self):
        self.assert_usage_error(["--config"], "Option 'config' is missing an argument")

    def test_empty_value(self):
        self.assert_usage_error(["--config="], "empty config file name")

    def test_positional_argument(self):
        self.assert_usage_error(["a.yaml"], "unexpected argument 'a.yaml'")


if __name__ == "__main__":
    unittest.main()
