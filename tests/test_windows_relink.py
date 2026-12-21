"""Asset-free regression checks for the Windows MinGW relink materials."""
import importlib.util
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from unittest.mock import patch


script_path = Path(__file__).resolve().parents[1] / 'tools/windows_relink.py'
module_spec = importlib.util.spec_from_file_location('windows_relink', script_path)
relink = importlib.util.module_from_spec(module_spec)
module_spec.loader.exec_module(relink)


class WindowsRelinkTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name).resolve()
        self.build = self.root / 'original build with spaces'
        self.build.mkdir()
        self.kit = self.root / 'relink kit'
        self.compiler = self.root / 'tool chain' / 'c++.exe'
        self.identity = {'triple': 'x86_64-w64-mingw32', 'version': '16.1.0',
                         'banner': 'c++ (test compiler) 16.1.0', 'sha256': 'b' * 64}
        for filename in ['object with spaces.obj', 'libproject.a', 'libavcodec.a',
                         'libavutil.a', 'exports.def', 'example.dll']:
            archive_header = b'!<arch>\n' if filename.endswith('.a') else b''
            (self.build / filename).write_bytes(archive_header + ('fixture: ' + filename).encode())
        self.arguments = [str(self.compiler), '-O3', '-DNDEBUG', '-shared', '-static',
                          '-static-libgcc', '-static-libstdc++', 'exports.def',
                          '-o', 'example.dll', '-Wl,--out-implib,example.dll.a',
                          '-Wl,--major-image-version,0,--minor-image-version,0',
                          'object with spaces.obj', 'libproject.a', 'libavcodec.a',
                          'libavutil.a', 'libproject.a', '-lkernel32']

    def command(self, arguments=None):
        return ('C:\\Windows\\system32\\cmd.exe /C "cd . && '
                + subprocess.list2cmdline(arguments or self.arguments)
                + ' && CMakeFiles\\post-build.bat ignored"')

    def export(self):
        details = {'compiler': self.compiler, 'compiler_identity': self.identity,
                   'source_revision': 'a' * 40, 'command': self.command()}
        with patch.object(relink, 'inspect_build', return_value=details):
            return relink.export_kit(self.build, 'example.dll', self.kit)

    def test_windows_quoting_round_trips_spaces_quotes_and_backslashes(self):
        arguments = ['C:\\tool chain\\c++.exe', 'folder\\', 'a\\"b',
                     'quoted "value"', '', 'path with spaces\\']
        self.assertEqual(relink.split_windows_arguments(subprocess.list2cmdline(arguments)), arguments)

    def test_only_link_segment_is_extracted_even_with_quoted_shell_characters(self):
        arguments = self.arguments + ['file && still one argument.obj']
        self.assertEqual(relink.extract_link_arguments(self.command(arguments)), arguments)

    def test_export_preserves_archive_order_and_has_no_original_paths(self):
        manifest = self.export()
        self.assertEqual(manifest['compiler'], self.identity)
        self.assertEqual(manifest['source_revision'], 'a' * 40)
        self.assertNotIn(str(self.build), json.dumps(manifest))
        self.assertNotIn(str(self.compiler), json.dumps(manifest))
        project_arguments = [argument for argument in manifest['arguments']
                             if argument.endswith('-libproject.a')]
        self.assertEqual(len(project_arguments), 2)
        self.assertEqual(project_arguments[0], project_arguments[1])
        self.assertEqual(set(manifest['ffmpeg_archives']), {'libavcodec.a', 'libavutil.a'})
        self.assertTrue((self.kit / 'relink.py').is_file())

    def test_deterministic_linker_arguments(self):
        flags = ["-shared", "-Wl,--gc-sections", "-Wl,--no-insert-timestamp",
                 "-Wl,--push-state,--whole-archive", "libproject.a", "-Wl,--pop-state",
                 "-o", "example.dll", "-Wl,--out-implib,libexample.dll.a"]
        args, files = relink.rewrite_link_arguments(flags, "example.dll", lambda arg: arg)
        self.assertEqual(files, ["example.dll", "libexample.dll.a"])
        self.assertEqual(args[-1], "-Wl,--out-implib,output/libexample.dll.a")
        with self.assertRaises(ValueError):
            relink.rewrite_link_arguments(flags+["-Wl,-Map,other.map"], "example.dll", lambda arg: arg)

    def test_relocation_uses_only_copied_inputs_without_running_post_build(self):
        self.export()
        relocated = self.root / 'relocated materials'
        self.kit.rename(relocated)
        shutil.rmtree(self.build)

        def fake_link(arguments, **options):
            self.assertEqual(options['cwd'], relocated / 'output')
            self.assertEqual(arguments[arguments.index('-o') + 1], 'example.dll')
            self.assertIn('-Wl,--out-implib,example.dll.a', arguments)
            self.assertFalse(options.get('shell', False))
            self.assertEqual(arguments[0], str(self.compiler))
            self.assertEqual(options['env']['PATH'].split(os.pathsep)[0], str(self.compiler.parent))
            self.assertNotIn('cmd.exe', ' '.join(arguments))
            self.assertNotIn('post-build', ' '.join(arguments))
            self.assertNotIn(str(self.build), ' '.join(arguments))
            (relocated / 'output/example.dll').write_bytes(b'relinked DLL')
            (relocated / 'output/example.dll.a').write_bytes(b'import archive')

        with patch.object(relink, 'compiler_identity', return_value=self.identity), \
                patch.object(relink.subprocess, 'run', side_effect=fake_link):
            result = relink.relink_kit(relocated, self.compiler)
        self.assertEqual(result['files']['example.dll'], relink.digest(relocated / 'output/example.dll'))

    def test_aliased_kit_and_compiler_use_canonical_paths(self):
        self.export()
        alias = self.root / '..' / self.root.name
        aliased_kit = alias / self.kit.name
        aliased_compiler = alias / self.compiler.relative_to(self.root)
        self.assertNotEqual(aliased_kit, self.kit)

        def fake_link(arguments, **options):
            self.assertEqual(options['cwd'], self.kit / 'output')
            self.assertEqual(arguments[0], str(self.compiler))
            self.assertEqual(options['env']['PATH'].split(os.pathsep)[0], str(self.compiler.parent))
            self.assertFalse(options.get('shell', False))
            (self.kit / 'output/example.dll').write_bytes(b'relinked DLL')
            (self.kit / 'output/example.dll.a').write_bytes(b'import archive')

        with patch.object(relink, 'compiler_identity', return_value=self.identity) as inspect_compiler, \
                patch.object(relink.subprocess, 'run', side_effect=fake_link):
            relink.relink_kit(aliased_kit, aliased_compiler)
        inspect_compiler.assert_called_once_with(self.compiler)

    def test_corrupt_or_missing_input_fails_before_compiler_runs(self):
        manifest = self.export()
        input_path = self.kit / next(iter(manifest['files']))
        for missing in [False, True]:
            with self.subTest(missing=missing):
                if missing:
                    input_path.unlink()
                else:
                    input_path.write_bytes(b'corrupted')
                with patch.object(relink, 'compiler_identity') as inspect_compiler:
                    with self.assertRaisesRegex(ValueError, 'input'):
                        relink.relink_kit(self.kit, self.compiler)
                    inspect_compiler.assert_not_called()

    def test_missing_build_input_does_not_create_destination(self):
        (self.build / 'libavcodec.a').unlink()
        with self.assertRaisesRegex(ValueError, 'input'):
            self.export()
        self.assertFalse(self.kit.exists())

    def test_existing_destination_is_never_overwritten(self):
        self.kit.mkdir()
        sentinel = self.kit / 'keep.txt'
        sentinel.write_text('keep')
        with self.assertRaisesRegex(ValueError, 'exists'):
            self.export()
        self.assertEqual(sentinel.read_text(), 'keep')

    def test_unsupported_link_options_and_commands_fail_closed(self):
        for unsupported in ['@hidden.rsp', '-Wl,@hidden.rsp', '-fplugin=evil.dll',
                            '-L/unknown/libraries', '-Wl,--output,outside.dll', '|']:
            with self.subTest(argument=unsupported):
                self.arguments.append(unsupported)
                with self.assertRaisesRegex(ValueError, 'Unsupported'):
                    self.export()
                self.arguments.pop()
                self.assertFalse(self.kit.exists())
        for command in ['powershell -Command anything', 'cmd /C "unexpected && c++ -shared"']:
            with self.assertRaisesRegex(ValueError, 'Unsupported'):
                relink.extract_link_arguments(command)

    def test_manifest_paths_cannot_escape_the_kit(self):
        manifest = self.export()
        manifest['files']['../outside.a'] = 'a' * 64
        (self.kit / 'manifest.json').write_text(json.dumps(manifest))
        with self.assertRaisesRegex(ValueError, 'input path'):
            relink.relink_kit(self.kit, self.compiler)

    def test_manifest_cannot_inject_unlisted_inputs_or_options(self):
        manifest = self.export()
        for argument in ['inputs/unlisted.a', '-specs=outside.specs', '-o', '../outside.dll']:
            with self.subTest(argument=argument):
                changed = dict(manifest, arguments=manifest['arguments'] + [argument])
                (self.kit / 'manifest.json').write_text(json.dumps(changed))
                with self.assertRaises(ValueError):
                    relink.relink_kit(self.kit, self.compiler)

    def test_compiler_mismatch_fails_before_link_or_output_creation(self):
        self.export()
        with patch.object(relink, 'compiler_identity', return_value=dict(self.identity, version='other')):
            with self.assertRaisesRegex(ValueError, 'compiler'):
                relink.relink_kit(self.kit, self.compiler)
        self.assertFalse((self.kit / 'output').exists())

    def test_ffmpeg_replacements_are_copied_hashed_and_used(self):
        self.export()
        replacement = self.root / 'modified ffmpeg'
        replacement.mkdir()
        for filename in ['libavcodec.a', 'libavutil.a']:
            (replacement / filename).write_bytes(b'!<arch>\n' + ('modified: ' + filename).encode())

        def fake_link(arguments, **options):
            for filename in ['libavcodec.a', 'libavutil.a']:
                self.assertIn('ffmpeg/' + filename, arguments)
                self.assertEqual((self.kit / 'output/ffmpeg' / filename).read_bytes(),
                                 (replacement / filename).read_bytes())
            (self.kit / 'output/example.dll').write_bytes(b'modified DLL')
            (self.kit / 'output/example.dll.a').write_bytes(b'modified import archive')

        with patch.object(relink, 'compiler_identity', return_value=self.identity), \
                patch.object(relink.subprocess, 'run', side_effect=fake_link):
            result = relink.relink_kit(self.kit, self.compiler, replacement)
        self.assertEqual(result['ffmpeg_replacements']['libavcodec.a'],
                         relink.digest(replacement / 'libavcodec.a'))

    def test_missing_replacement_and_existing_output_fail_without_linking(self):
        self.export()
        with patch.object(relink, 'compiler_identity', return_value=self.identity):
            with self.assertRaisesRegex(ValueError, 'replacement'):
                relink.relink_kit(self.kit, self.compiler, self.root / 'missing')
            (self.kit / 'output').mkdir()
            with self.assertRaisesRegex(ValueError, 'exists'):
                relink.relink_kit(self.kit, self.compiler)

    def test_missing_partial_or_aliased_ffmpeg_metadata_cannot_cancel_requested_replacements(self):
        manifest = self.export()
        archives = manifest['ffmpeg_archives']
        invalid_maps = [{}, {'libavcodec.a': archives['libavcodec.a']},
                        {'libavcodec.a': archives['libavutil.a'],
                         'libavutil.a': archives['libavcodec.a']}]
        for invalid_map in invalid_maps:
            with self.subTest(archives=invalid_map):
                changed = dict(manifest, ffmpeg_archives=invalid_map)
                (self.kit / 'manifest.json').write_text(json.dumps(changed))
                with patch.object(relink, 'compiler_identity') as inspect_compiler:
                    with self.assertRaisesRegex(ValueError, 'FFmpeg'):
                        relink.relink_kit(self.kit, self.compiler, self.root / 'missing')
                    inspect_compiler.assert_not_called()
                self.assertFalse((self.kit / 'output').exists())

    def test_thin_archive_cannot_retain_dependencies_on_the_original_tree(self):
        (self.build / 'libproject.a').write_bytes(b'!<thin>\nexternal-member.obj')
        with self.assertRaisesRegex(ValueError, 'archive'):
            self.export()
        self.assertFalse(self.kit.exists())

    def test_unsupported_generator_and_dirty_sources_are_rejected(self):
        cache = self.build / 'CMakeCache.txt'
        cache.write_text('CMAKE_GENERATOR:INTERNAL=Visual Studio 17 2022\n')
        with self.assertRaisesRegex(ValueError, 'Ninja'):
            relink.inspect_build(self.build, 'example.dll')
        cache.write_text('CMAKE_GENERATOR:INTERNAL=Ninja\n'
                         f'CMAKE_HOME_DIRECTORY:INTERNAL={self.root}\n'
                         f'CMAKE_CXX_COMPILER:FILEPATH={self.compiler}\n'
                         'CMAKE_MAKE_PROGRAM:FILEPATH=ninja.exe\n')
        with patch.object(relink, 'run_text', return_value=' M source.cpp'):
            with self.assertRaisesRegex(ValueError, 'clean'):
                relink.inspect_build(self.build, 'example.dll')

    def test_release_uses_git_relative_prefix(self):
        for prefix in ('', 'src/'):
            with patch.object(relink, 'run_text', side_effect=['', prefix, 'a' * 40]) as run:
                self.assertEqual(relink.source_identity(self.root, self.build), 'a' * 40)
                self.assertEqual(run.call_args_list[1].args[0][-1], '--show-prefix')
        with patch.object(relink, 'run_text', side_effect=['', 'nested/src/']):
            with self.assertRaisesRegex(ValueError, 'pinned checkout'):
                relink.source_identity(self.root, self.build)

    def test_nested_export_cannot_claim_the_parent_revision(self):
        source = self.root / "src/build/launch/src"
        source.mkdir(parents=True)
        build = source / "build/runtime"
        record = self.root / "src/build/launch-source.sha256"
        record.write_bytes(b"inventory")
        for env in ({}, {"KIKI_LOCAL_PREVIEW": "1", "CI": "1"}):
            with patch.dict(os.environ, env, clear=True), \
                    patch.object(relink, 'run_text', side_effect=['', 'src/build/launch/src/']):
                with self.assertRaisesRegex(ValueError, "pinned checkout"):
                    relink.source_identity(source, build)
        with patch.dict(os.environ, {"KIKI_LOCAL_PREVIEW": "1"}, clear=True), \
                patch.object(relink, 'run_text', side_effect=['', 'src/build/launch/src/']), \
                patch.object(relink.subprocess, 'run') as verify:
            self.assertEqual(relink.source_identity(source, build), "local-sha256-" + relink.digest(record))
            self.assertIn("--verify", verify.call_args.args[0])
            self.assertTrue(verify.call_args.kwargs["check"])

    def test_ninja_rule_is_queried_and_response_files_are_expanded(self):
        (self.build / 'CMakeCache.txt').write_text(
            '# CMake cache header\n\n'
            'CMAKE_GENERATOR:INTERNAL=Ninja\n'
            f'CMAKE_HOME_DIRECTORY:INTERNAL={self.root}\n'
            '\n//CXX compiler.\n'
            f'CMAKE_CXX_COMPILER:FILEPATH={self.compiler}\n'
            'CMAKE_MAKE_PROGRAM:FILEPATH=ninja.exe\n')
        query = 'example.dll:\n  input: CXX_MODULE_LIBRARY_LINKER__Example_Release\n'
        database = json.dumps([{'output': 'example.dll', 'directory': str(self.build),
                                'command': self.command()}])
        with patch.object(relink, 'compiler_identity', return_value=self.identity), \
                patch.object(relink, 'run_text', side_effect=['', '', 'a' * 40, query, database]) as run:
            details = relink.inspect_build(self.build, 'example.dll')
        self.assertEqual(details['command'], self.command())
        self.assertEqual(run.call_args_list[-1].args[0],
                         ['ninja.exe', '-C', self.build, '-t', 'compdb', '-x',
                          'CXX_MODULE_LIBRARY_LINKER__Example_Release'])

    def test_unsupported_compiler_platform_is_rejected(self):
        with patch.object(relink.os, 'name', 'posix'):
            with self.assertRaisesRegex(ValueError, 'Windows'):
                relink.compiler_identity(self.compiler)
        with patch.object(relink.os, 'name', 'nt'), \
                patch.object(relink, 'run_text', side_effect=['aarch64-linux-gnu', 'GNU compiler']):
            with self.assertRaisesRegex(ValueError, 'Unsupported compiler'):
                relink.compiler_identity(self.compiler)


if __name__ == '__main__':
    unittest.main()
