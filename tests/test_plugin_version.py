"""Check the plugin version metadata without modifying the checkout."""

import os
from pathlib import Path
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]


class PluginVersionTests(unittest.TestCase):
    def generate(self, source, output, *, ci=True):
        env = os.environ.copy()
        if ci:
            env["GITHUB_ACTIONS"] = "true"
        else:
            env.pop("GITHUB_ACTIONS", None)
        return subprocess.run(
            ["cmake", f"-DSOURCE={source}", f"-DOUTPUT={output}",
             "-P", str(ROOT / "cmake/PluginVersion.cmake")],
            capture_output=True, text=True, env=env)

    def test_git_version_and_incremental_build(self):
        def git(*args):
            return subprocess.check_output(["git", "-C", str(ROOT), *args], text=True).strip()

        if not (ROOT / ".git").exists():
            self.skipTest("source archive")
        with tempfile.TemporaryDirectory() as folder:
            output = Path(folder) / "generated" / "KikiBuildVersion.h"
            result = self.generate(ROOT, output)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(output.read_text().splitlines(), [
                f'#define KIKI_PLUGIN_REVISION {git("rev-list", "--count", "HEAD")}',
                f'#define KIKI_PLUGIN_SHA "{git("rev-parse", "--short", "HEAD")}"',
            ])
            stamp = output.stat().st_mtime_ns
            self.assertEqual(self.generate(ROOT, output).returncode, 0)
            self.assertEqual(stamp, output.stat().st_mtime_ns)

    def test_missing_checkout_must_not_stamp_ci_artifact(self):
        with tempfile.TemporaryDirectory() as folder:
            output = Path(folder) / "KikiBuildVersion.h"
            source = Path(folder) / "no-checkout"
            self.assertNotEqual(self.generate(source, output).returncode, 0)
            self.assertFalse(output.exists())
            self.assertEqual(self.generate(source, output, ci=False).returncode, 0)
            self.assertIn('#define KIKI_PLUGIN_SHA "unknown"', output.read_text())
