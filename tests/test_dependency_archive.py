"""Asset-free download integrity and extraction contracts."""
import bz2
from contextlib import redirect_stderr
import hashlib
import importlib.util
import io
from pathlib import Path
import tarfile
import tempfile
import sys
import unittest
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[1]
HELPER = ROOT / 'tools/dependency_archive.py'


class DependencyArchiveTests(unittest.TestCase):
    def setUp(self):
        self.assertTrue(HELPER.is_file(), 'shared verifier must exist')
        specification = importlib.util.spec_from_file_location('dependency_archive', HELPER)
        self.helper = importlib.util.module_from_spec(specification)
        specification.loader.exec_module(self.helper)
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.work = Path(temporary.name) / 'work with spaces'
        self.work.mkdir()
        self.archive_name = 'fixture.tar.gz'
        buffer = io.BytesIO()
        with tarfile.open(fileobj=buffer, mode='w:gz') as archive:
            for member_name, payload in [('upstream/headers/api.h', b'header bytes\n'),
                                         ('upstream/LICENSE', b'notice bytes\n'),
                                         ('upstream/unselected.bin', b'not staged')]:
                member = tarfile.TarInfo(member_name)
                member.size = len(payload)
                archive.addfile(member, io.BytesIO(payload))
        self.payload = buffer.getvalue()
        self.record = {'url': 'https://upstream.invalid/fixture.tar.gz',
                       'sha256': hashlib.sha256(self.payload).hexdigest(), 'format': 'tar'}

    def stage(self, downloaded=None, members=None):
        response = io.BytesIO(self.payload if downloaded is None else downloaded)
        with patch.object(self.helper, 'urlopen', return_value=response) as request:
            destination = self.helper.stage_archive(self.archive_name, self.record,
                self.work, 'fixture', members or ['upstream/headers', 'upstream/LICENSE'])
        return destination, request

    def test_verified_download_extracts_only_selected_inputs(self):
        destination, request = self.stage()
        self.assertEqual((destination / 'upstream/headers/api.h').read_bytes(), b'header bytes\n')
        self.assertEqual((destination / 'upstream/LICENSE').read_bytes(), b'notice bytes\n')
        self.assertFalse((destination / 'upstream/unselected.bin').exists())
        self.assertEqual((self.work / 'archives' / self.archive_name).read_bytes(), self.payload)
        request.assert_called_once()

    def test_download_mismatch_fails_before_extraction_and_removes_partial(self):
        destination = self.work / 'fixture'
        destination.mkdir()
        (destination / 'previous.h').write_bytes(b'previous staged bytes')
        with patch.object(self.helper, 'extract_archive') as extraction:
            with self.assertRaisesRegex(ValueError, 'SHA-256 mismatch'):
                self.stage(downloaded=b'wrong bytes')
            extraction.assert_not_called()
        self.assertEqual((destination / 'previous.h').read_bytes(), b'previous staged bytes')
        self.assertEqual(list((self.work / 'archives').iterdir()), [])

    def test_cached_mismatch_does_not_trust_old_version_marker(self):
        cache = self.work / 'archives'
        cache.mkdir()
        (cache / self.archive_name).write_bytes(b'corrupt cached archive')
        destination = self.work / 'fixture'
        destination.mkdir()
        (destination / 'cache.txt').write_text('matching old version')
        (destination / 'unchecked.h').write_text('stale')
        with patch.object(self.helper, 'extract_archive') as extraction:
            with self.assertRaisesRegex(ValueError, 'SHA-256 mismatch'):
                self.stage()
            extraction.assert_not_called()
        self.assertTrue((destination / 'unchecked.h').exists())

    def test_valid_archive_rebuilds_extraction_instead_of_trusting_cached_files(self):
        destination, _ = self.stage()
        (destination / 'upstream/headers/api.h').write_bytes(b'corrupt extracted file')
        (destination / 'extra.h').write_bytes(b'old unverified file')
        with patch.object(self.helper, 'urlopen', side_effect=AssertionError('unexpected download')):
            self.helper.stage_archive(self.archive_name, self.record, self.work,
                'fixture', ['upstream/headers', 'upstream/LICENSE'])
        self.assertEqual((destination / 'upstream/headers/api.h').read_bytes(), b'header bytes\n')
        self.assertFalse((destination / 'extra.h').exists())

    def test_restaging_survives_a_busy_rename_and_leaves_no_old_files(self):
        destination, _ = self.stage()
        (destination / 'extra.h').write_bytes(b'old unverified file')
        original = Path.replace
        refused = []

        def busy_once(path, target):
            # Windows refuses the first rename while handles on the old files close.
            if not refused:
                refused.append(path)
                raise PermissionError(5, 'Access is denied')
            return original(path, target)

        with patch.object(Path, 'replace', busy_once), patch.object(self.helper.time, 'sleep') as wait:
            self.helper.stage_archive(self.archive_name, self.record, self.work,
                'fixture', ['upstream/headers', 'upstream/LICENSE'])
        self.assertTrue(refused)
        wait.assert_called_once()
        self.assertFalse((destination / 'extra.h').exists())
        self.assertEqual((destination / 'upstream/headers/api.h').read_bytes(), b'header bytes\n')
        self.assertEqual(sorted(p.name for p in self.work.iterdir()), ['archives', 'fixture'])

    def test_lasting_refusal_keeps_the_previous_destination(self):
        destination, _ = self.stage()
        (destination / 'marker.h').write_bytes(b'previous')
        original = Path.replace

        def refuse_new(path, target):
            if '.verified-' in path.name:
                raise PermissionError(5, 'Access is denied')
            return original(path, target)

        with patch.object(Path, 'replace', refuse_new), patch.object(self.helper.time, 'sleep'), \
                self.assertRaises(PermissionError):
            self.helper.stage_archive(self.archive_name, self.record, self.work,
                'fixture', ['upstream/headers', 'upstream/LICENSE'])
        self.assertEqual((destination / 'marker.h').read_bytes(), b'previous')
        self.assertEqual(sorted(p.name for p in self.work.iterdir()), ['archives', 'fixture'])

    def test_undeletable_old_directory_warns_and_the_next_run_removes_it(self):
        destination, _ = self.stage()
        (destination / 'extra.h').write_bytes(b'old unverified file')
        original = self.helper.shutil.rmtree

        def refuse_stale(path, *args, **kwargs):
            if '.stale-' in Path(path).name:
                raise PermissionError(5, 'Access is denied')
            return original(path, *args, **kwargs)

        warnings = io.StringIO()
        with patch.object(self.helper.shutil, 'rmtree', refuse_stale), patch.object(self.helper.time, 'sleep'), \
                redirect_stderr(warnings):
            self.helper.stage_archive(self.archive_name, self.record, self.work,
                'fixture', ['upstream/headers', 'upstream/LICENSE'])
        self.assertIn('could not remove fixture.stale-', warnings.getvalue())
        self.assertFalse((destination / 'extra.h').exists())
        self.assertEqual((destination / 'upstream/headers/api.h').read_bytes(), b'header bytes\n')
        leftovers = [p for p in self.work.iterdir() if '.stale-' in p.name]
        self.assertEqual(len(leftovers), 1)
        self.assertTrue((leftovers[0] / 'extra.h').exists())
        # The next run, even one that changes nothing else, removes the earlier backup.
        self.helper.stage_archive(self.archive_name, self.record, self.work,
            'fixture', ['upstream/headers', 'upstream/LICENSE'])
        self.assertEqual(sorted(p.name for p in self.work.iterdir()), ['archives', 'fixture'])

    def test_backup_survives_until_a_verified_replacement_is_installed(self):
        destination, _ = self.stage()
        (destination / 'marker.h').write_bytes(b'only copy')
        original = Path.replace

        def swap_and_rollback_fail(path, target):
            # The old folder moves aside, then installing and restoring both fail.
            if '.stale-' in Path(target).name:
                return original(path, target)
            raise PermissionError(5, 'Access is denied')

        with patch.object(Path, 'replace', swap_and_rollback_fail), patch.object(self.helper.time, 'sleep'), \
                self.assertRaises(PermissionError):
            self.helper.stage_archive(self.archive_name, self.record, self.work,
                'fixture', ['upstream/headers', 'upstream/LICENSE'])
        backup, = [p for p in self.work.iterdir() if '.stale-' in p.name]
        self.assertFalse(destination.exists())
        # A run whose archive check fails installs nothing and keeps the backup.
        cached = self.work / 'archives' / self.archive_name
        cached.write_bytes(b'corrupt cached archive')
        with self.assertRaisesRegex(ValueError, 'SHA-256 mismatch'):
            self.stage()
        self.assertEqual((backup / 'marker.h').read_bytes(), b'only copy')
        # A good run (after the corrupt cache is cleared) installs the verified
        # directory, then removes the backup.
        cached.unlink()
        self.stage()
        self.assertEqual((destination / 'upstream/headers/api.h').read_bytes(), b'header bytes\n')
        self.assertEqual(sorted(p.name for p in self.work.iterdir()), ['archives', 'fixture'])

    def test_missing_selected_member_preserves_previous_destination(self):
        destination, _ = self.stage()
        with self.assertRaisesRegex(ValueError, 'Missing archive member'):
            self.stage(members=['upstream/headers', 'upstream/missing.h'])
        self.assertEqual((destination / 'upstream/LICENSE').read_bytes(), b'notice bytes\n')
        self.assertFalse(list(self.work.glob('fixture.verified-*')))

    def test_bzip2_payload_keeps_expected_filename(self):
        self.archive_name = 'decoder.dll.bz2'
        self.payload = bz2.compress(b'decoder fixture')
        self.record.update(sha256=hashlib.sha256(self.payload).hexdigest(), format='bz2')
        destination, _ = self.stage()
        self.assertEqual((destination / 'decoder.dll').read_bytes(), b'decoder fixture')

    def test_extraction_failure_never_publishes_partial_directory(self):
        with patch.object(self.helper, 'extract_archive', side_effect=ValueError('invalid archive')):
            with self.assertRaisesRegex(ValueError, 'invalid archive'):
                self.stage()
        self.assertFalse((self.work / 'fixture').exists())
        self.assertFalse(list(self.work.glob('fixture.verified-*')))

    def test_selected_traversal_and_links_are_rejected_before_publication(self):
        for member_name, member_type in [('upstream/headers/../../../escaped.h', tarfile.REGTYPE),
                                         ('upstream/headers/link.h', tarfile.SYMTYPE),
                                         ('upstream/headers/link.h', tarfile.LNKTYPE)]:
            with self.subTest(member=member_name, kind=member_type):
                buffer = io.BytesIO()
                with tarfile.open(fileobj=buffer, mode='w:gz') as archive:
                    member = tarfile.TarInfo(member_name)
                    member.type = member_type
                    member.linkname = '../../outside'
                    archive.addfile(member, io.BytesIO())
                self.payload = buffer.getvalue()
                self.record['sha256'] = hashlib.sha256(self.payload).hexdigest()
                cached = self.work / 'archives' / self.archive_name
                cached.unlink(missing_ok=True)
                with self.assertRaisesRegex(ValueError, 'Unsafe|Non-regular'):
                    self.stage()
                self.assertFalse((self.work / 'fixture').exists())
                self.assertFalse((self.work.parent / 'escaped.h').exists())

    def test_unknown_archive_is_rejected_without_downloading(self):
        import subprocess
        import sys
        result = subprocess.run([sys.executable, str(HELPER), '--archive', 'not-reviewed.tar.gz',
            '--work-dir', str(self.work), '--destination', 'fixture'], capture_output=True, text=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('no reviewed checksum', result.stderr)
        self.assertFalse((self.work / 'archives').exists())

    def test_retired_cisco_archives_cannot_enter_production_staging(self):
        for archive_name in ['openh264-2.6.0-win64.dll.bz2',
                             'libopenh264-2.6.0-mac-arm64.dylib.bz2',
                             'libopenh264-2.6.0-linux64.8.so.bz2',
                             'libopenh264-2.6.0-linux-arm64.8.so.bz2']:
            arguments = [str(HELPER), '--archive', archive_name,
                         '--work-dir', str(self.work), '--destination', 'retired-decoder']
            with self.subTest(archive=archive_name), patch.object(sys, 'argv', arguments), \
                    patch.object(self.helper, 'stage_archive') as stage_archive, \
                    redirect_stderr(io.StringIO()):
                with self.assertRaises(SystemExit) as stopped:
                    self.helper.main()
                self.assertEqual(stopped.exception.code, 2)
                stage_archive.assert_not_called()

    def test_paths_outside_work_and_non_https_sources_are_rejected(self):
        for destination_name in ['..', '../escape', 'archives', '/absolute']:
            with self.subTest(destination=destination_name), self.assertRaises(ValueError):
                self.helper.stage_archive(self.archive_name, self.record, self.work,
                    destination_name, ['upstream/LICENSE'])
        self.record['url'] = 'http://upstream.invalid/fixture.tar.gz'
        with self.assertRaisesRegex(ValueError, 'HTTPS'):
            self.stage()


class PlatformArchiveIntegrationTests(unittest.TestCase):
    def test_arm_diagnostics_do_not_stage_a_runtime(self):
        for platform in ['macos-arm64', 'linux-aarch64']:
            source = (ROOT / 'platforms' / platform / 'external.sh').read_text()
            self.assertIn('exit 2', source)
            self.assertNotIn('dependency_archive.py', source)
            self.assertNotIn('compose.sh', source)

    def test_all_platforms_use_verified_archives_without_version_cache_bypass(self):
        recipe = (ROOT / 'platforms/compose.sh').read_text()
        self.assertIn('py=python3', recipe)
        self.assertIn('"$py" tools/dependency_archive.py --archive "$vpx.tar.gz"', recipe)
        self.assertIn('"$py" tools/dependency_archive.py --archive "$cef.tar.bz2"', recipe)
        for platform in ['windows-mingw-x64', 'linux-x64']:
            with self.subTest(platform=platform):
                wrapper = (ROOT / 'platforms' / platform / 'external.sh').read_text()
                self.assertIn('platform=' + platform, wrapper)
                self.assertIn('source platforms/compose.sh', wrapper)
                source = wrapper + recipe
                self.assertNotIn('CEF_FOUND_VERSION', source)
                self.assertNotIn('OPENH264_FOUND', source)
                self.assertNotIn('VPINBALL_FOUND_SHA', source)
                self.assertNotIn('curl --', source)


if __name__ == '__main__':
    unittest.main()
