"""Local previews may use any staged SDK; candidates need the approved, unmarked SDK."""
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

PLUGIN = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(PLUGIN / 'tools'))
module_spec = importlib.util.spec_from_file_location('compose_bundle', PLUGIN / 'tools/compose_bundle.py')
compose = importlib.util.module_from_spec(module_spec)
module_spec.loader.exec_module(compose)

APPROVED = 'a' * 40
BUILD_ID = 'c' * 64


def sdk_check():
    """The pinned SDK check: from the SDK the build uses (KIKI_SDK), else a sibling Kiki checkout."""
    pinned = (PLUGIN / 'cmake/KikiSdk.sha256').read_text().split()[0]
    for path in (Path(os.environ['KIKI_SDK']) / 'cmake/KikiSdk.cmake' if os.environ.get('KIKI_SDK') else None,
                 PLUGIN.parent / 'kiki/runtime/cmake/KikiSdk.cmake'):
        if path and path.is_file() and hashlib.sha256(path.read_bytes().replace(b'\r', b'')).hexdigest() == pinned:
            return path
    return None


def write_sums(sdk):
    (sdk / 'SHA256SUMS').write_bytes(''.join(
        hashlib.sha256(p.read_bytes()).hexdigest() + '  ' + p.relative_to(sdk).as_posix() + '\n'
        for p in sorted(sdk.rglob('*')) if p.is_file() and p.name != 'SHA256SUMS').encode())


needs_check = unittest.skipUnless(sdk_check() and shutil.which('cmake'), 'needs CMake and a Kiki SDK (set KIKI_SDK)')


class LocalPreviewTest(unittest.TestCase):
    def setUp(self):
        # Local previews are refused in CI; these cases run the check as a developer would.
        self.enterContext(patch.dict(os.environ))
        for name in ('CI', 'GITHUB_ACTIONS', 'KIKI_LOCAL_PREVIEW'):
            os.environ.pop(name, None)
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.root = Path(scratch.name)
        self.sdk = self.root / 'sdk'
        files = {name: b'staged' for name in (
            'tests/host_abi.py', 'generated/kiki_host_catalog.h', 'generated/kiki_profile_manifest_ids.inc',
            'generated/kiki_spike2_machines.inc', 'include/kiki/kiki_runtime.h', 'include/kiki/kiki_game_formats.h',
            'include/kiki/kiki_rom_profiles.h', 'include/kiki/kiki_save_paths.h',
            'include/host_api/tools.hpp', 'include/host_api/tools.inc', 'libkiki_runtime.dll.a')}
        files['generated/identity.txt'] = b'kiki_runtime\n' + BUILD_ID.encode() + b'\nA32\n3\n'
        files['generated/kiki_profile_pairs.inc'] = b''.join(b'    {"spike2", "G%d/1.0"},\n' % i for i in range(3))
        files['kiki_runtime.dll'] = b'runtime ' + BUILD_ID.encode()
        files['cmake/KikiSdk.cmake'] = sdk_check().read_bytes() if sdk_check() else b''
        for name, data in files.items():
            (self.sdk / name).parent.mkdir(parents=True, exist_ok=True)
            (self.sdk / name).write_bytes(data)
        self.set_revision(APPROVED)

    def set_revision(self, revision):
        (self.sdk / 'revision.txt').write_bytes(revision.encode() + b'\n')
        write_sums(self.sdk)

    def verify(self, preview=False, approved=APPROVED):
        return compose.verify_sdk(self.sdk, preview, approved)['revision']

    @needs_check
    def test_candidate_accepts_the_approved_sdk(self):
        self.assertEqual(self.verify(), APPROVED)
        self.assertEqual(compose.verify_sdk(self.sdk, False, APPROVED)['build_id'], BUILD_ID)

    @needs_check
    def test_candidate_rejects_preview_sdk(self):
        (self.sdk / 'preview.txt').write_bytes(b'owner ' + b'd' * 40 + b'\n M source.txt\n')
        write_sums(self.sdk)
        with self.assertRaisesRegex(ValueError, 'local preview SDK'):
            self.verify()
        self.assertEqual(self.verify(True), APPROVED)

    @needs_check
    def test_candidate_rejects_other_revision(self):
        # A checksum-valid SDK fixture staged from another engine revision than the approved one.
        self.set_revision('e' * 40)
        with self.assertRaisesRegex(ValueError, 'is not the approved'):
            self.verify()
        self.assertEqual(self.verify(approved='e' * 40), 'e' * 40)
        self.assertEqual(self.verify(True), 'e' * 40)

    @needs_check
    def test_candidate_needs_an_approved_revision(self):
        for approved in (None, '', 'main', APPROVED[:12], APPROVED.upper()):
            with self.subTest(approved=approved), self.assertRaisesRegex(ValueError, 'expected_sdk_revision'):
                self.verify(approved=approved)
        # Previews take any local SDK and need no approved revision.
        self.assertEqual(self.verify(True, approved=None), APPROVED)

    @needs_check
    def test_other_runtime_is_refused(self):
        identity = self.sdk / 'generated/identity.txt'
        for text, reason in ((b'kiki_other_runtime\n' + BUILD_ID.encode() + b'\nA32\n3\n', 'this host takes kiki_runtime'),
                             (b'kiki_runtime\n' + BUILD_ID.encode() + b'\nA32+A64\n3\n', 'CPU frontends'),
                             (b'kiki_runtime\n' + b'd' * 64 + b'\nA32\n3\n', 'does not match the SDK identity')):
            with self.subTest(reason=reason):
                identity.write_bytes(text)
                write_sums(self.sdk)
                with self.assertRaisesRegex(ValueError, reason):
                    self.verify()

    @needs_check
    def test_sdk_does_not_decide_its_own_validity(self):
        # A permissive checker inside the SDK is refused before it runs.
        check = self.sdk / 'cmake/KikiSdk.cmake'
        check.write_bytes(b'function(kiki_sdk_check)\nendfunction()\n')
        write_sums(self.sdk)
        with self.assertRaisesRegex(ValueError, 'differs from the pinned check'):
            self.verify()
        # Line ends do not change the digest.
        check.write_bytes(sdk_check().read_bytes().replace(b'\n', b'\r\n'))
        write_sums(self.sdk)
        self.assertEqual(self.verify(), APPROVED)

    @needs_check
    def test_count_matches_the_public_pairs(self):
        pairs = self.sdk / 'generated/kiki_profile_pairs.inc'
        pairs.write_bytes(pairs.read_bytes() + b'    {"spike2", "EXTRA/1.0"},\n')
        write_sums(self.sdk)
        with self.assertRaisesRegex(ValueError, 'public pairs'):
            self.verify()

    @unittest.skipUnless(os.getenv('KIKI_SDK'), 'set KIKI_SDK to check the staged runtime')
    def test_cpu_notices_match_the_plugin_bundle(self):
        notices = Path(os.environ['KIKI_SDK']) / 'notices/runtime-cpu-notices.json'
        cpu = json.loads(notices.read_bytes())
        self.assertEqual(cpu['frontends'], 'A32')
        self.assertEqual(cpu['revision'], compose.DYNARMIC_PIN,
                         'Review the Dynarmic pin when the public SDK changes')

    def test_plugin_does_not_pin_kiki(self):
        # Kiki's release lock names the plugin; the plugin must not name Kiki back.
        config = (PLUGIN / 'platforms/config.sh').read_text()
        self.assertNotRegex(config, r'(?m)^KIKI_[A-Z0-9_]*SHA=')
        self.assertRegex(config, r'(?m)^VPINBALL_SHA=[0-9a-f]{40}$')

    @needs_check
    def test_revision_format(self):
        for revision in (b'A' * 40 + b'\n', b'a' * 40 + b'\r\n', b'a' * 40, b'a' * 39 + b'\n'):
            (self.sdk / 'revision.txt').write_bytes(revision)
            write_sums(self.sdk)
            with self.assertRaisesRegex(ValueError, 'invalid revision.txt'):
                self.verify(True)

    @needs_check
    def test_inventory_covers_every_file(self):
        extra = self.sdk / 'generated/helpers.inc'
        extra.write_bytes(b'x')
        with self.assertRaisesRegex(ValueError, 'unrecorded file'):
            self.verify(True)
        extra.unlink()
        (self.sdk / 'generated/identity.txt').write_bytes(b'kiki_other\n')
        with self.assertRaisesRegex(ValueError, 'changed after staging'):
            self.verify(True)
        sums = self.sdk / 'SHA256SUMS'
        write_sums(self.sdk)
        sums.write_bytes(sums.read_bytes().replace(b'\n', b'\r\n'))
        with self.assertRaisesRegex(ValueError, 'invalid inventory'):
            self.verify(True)

    def test_preview_is_rejected_in_ci(self):
        for ci in ({'CI': '1'}, {'GITHUB_ACTIONS': 'true'}):
            with patch('os.environ', {'KIKI_LOCAL_PREVIEW': '1', **ci}), \
                    self.assertRaisesRegex(ValueError, 'No previews in CI'):
                compose.assemble(self.root, self.sdk, self.root / 'payload', 'linux-x64')
        self.assertFalse((self.root / 'payload').exists())

    @unittest.skipUnless(shutil.which('bash') and (os.name != 'nt' or os.environ.get('MSYSTEM')),
                         'bash is required')
    def test_build_script_rejects_ci_previews_and_missing_sdk(self):
        def run(*args, **env):
            environment = {'PATH': os.environ['PATH'], **env}
            for name in ('SYSTEMROOT', 'MSYSTEM'):
                if name in os.environ:
                    environment[name] = os.environ[name]
            return subprocess.run([shutil.which('bash'), 'build.sh', *args], cwd=PLUGIN, env=environment,
                                  capture_output=True, text=True)

        for ci in ({'CI': '1'}, {'GITHUB_ACTIONS': 'true'}):
            result = run('--local', '--sdk', self.sdk.as_posix(), **ci)
            self.assertEqual(result.returncode, 2)
            self.assertIn('forbidden in CI', result.stderr)
        for args in (('--local',), ('--sdk',), ('--unknown', '--sdk', self.sdk.as_posix())):
            result = run(*args)
            self.assertEqual(result.returncode, 2)
            self.assertIn('Usage', result.stderr)
        # The SDK check validates the revision itself; the script only requires one.
        for home in ({}, {'PROJECT_HOME': ''}):
            result = run('--sdk', self.sdk.as_posix(), **home)
            self.assertEqual(result.returncode, 2)
            self.assertIn('PROJECT_HOME', result.stderr)


if __name__ == '__main__':
    unittest.main()
