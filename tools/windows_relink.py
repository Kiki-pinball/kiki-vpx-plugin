"""Export and use relocatable relink inputs for Windows x64 MinGW/Ninja DLLs."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys


FFMPEG_ARCHIVES = {'libavformat.a', 'libavcodec.a', 'libswscale.a', 'libavutil.a'}
LINK_FLAGS = {'-O3', '-DNDEBUG', '-shared', '-static', '-static-libgcc', '-static-libstdc++',
              '-Wl,--no-insert-timestamp', '-Wl,--gc-sections',
              '-Wl,--push-state,--whole-archive', '-Wl,--pop-state'}


def digest(path):
    with path.open('rb') as source:
        return hashlib.file_digest(source, 'sha256').hexdigest()


def verify_archive(path):
    if path.suffix.lower() == '.a':
        with path.open('rb') as archive:
            if archive.read(8) != b'!<arch>\n':
                raise ValueError('Unsupported archive; expected a self-contained archive: ' + path.name)


def run_text(arguments):
    return subprocess.run([str(argument) for argument in arguments], check=True,
                          capture_output=True, text=True, shell=False).stdout.strip()


def split_windows_arguments(command):
    """Read Windows backslash/quote rules without involving a command shell."""
    arguments = []
    position = 0
    while position < len(command):
        if command[position].isspace():
            position += 1
            continue
        characters = []
        quoted = False
        while position < len(command) and (quoted or not command[position].isspace()):
            character = command[position]
            if character == '\\':
                backslash_start = position
                while position < len(command) and command[position] == '\\':
                    position += 1
                backslash_count = position - backslash_start
                if position < len(command) and command[position] == '"':
                    characters.append('\\' * (backslash_count // 2))
                    if backslash_count % 2:
                        characters.append('"')
                    else:
                        quoted = not quoted
                    position += 1
                else:
                    characters.append('\\' * backslash_count)
                continue
            if character == '"':
                quoted = not quoted
            else:
                characters.append(character)
            position += 1
        if quoted:
            raise ValueError('Unsupported unmatched Windows command quote')
        arguments.append(''.join(characters))
    return arguments


def extract_link_arguments(command):
    wrapper = re.match(r'^(?:"[^"\r\n]*[\\/]cmd\.exe"|[^"\r\n]*[\\/]cmd\.exe) /C "cd \. && ',
                       command, re.IGNORECASE)
    if not wrapper:
        raise ValueError('Unsupported command wrapper; expected the CMake Windows Ninja link rule')
    segment = command[wrapper.end():]
    quoted = False
    backslashes = 0
    for position, character in enumerate(segment):
        if character == '"' and backslashes % 2 == 0:
            quoted = not quoted
        if not quoted and segment[position:position + 2] == '&&':
            return split_windows_arguments(segment[:position].strip())
        backslashes = backslashes + 1 if character == '\\' else 0
    raise ValueError('Unsupported command; no separate post-build boundary')


def compiler_identity(compiler):
    if os.name != 'nt' or compiler.suffix.lower() != '.exe':
        raise ValueError('Only Windows x64 MinGW GCC executables are supported')
    triple = run_text([compiler, '-dumpmachine'])
    banner = run_text([compiler, '--version'])
    if triple != 'x86_64-w64-mingw32' or 'Free Software Foundation' not in banner:
        raise ValueError('Unsupported compiler; expected Windows x64 MinGW GCC')
    return {'triple': triple, 'version': run_text([compiler, '-dumpfullversion', '-dumpversion']),
            'banner': banner.splitlines()[0], 'sha256': digest(compiler)}


def source_identity(source, build):
    """An isolated preview cannot inherit the parent checkout's Git revision."""
    if run_text(['git', '-C', source, 'status', '--porcelain', '--untracked-files=no']):
        raise ValueError('Source must be clean; tracked modifications cannot identify a release build')
    # A relative prefix has the same spelling under MSYS Git and Git for Windows.
    prefix = run_text(['git', '-C', source, 'rev-parse', '--show-prefix'])
    if prefix in ('', 'src/'):
        return run_text(['git', '-C', source, 'rev-parse', 'HEAD'])
    if (os.environ.get('KIKI_LOCAL_PREVIEW') != '1' or os.environ.get('CI') or
            os.environ.get('GITHUB_ACTIONS') or prefix != 'src/build/launch/src/' or
            build.resolve() != source.resolve() / 'build/runtime'):
        raise ValueError('Build source must belong to its own pinned checkout')
    root = source.resolve().parents[3]
    subprocess.run([sys.executable, '-B', root / 'tools/launch/prepare.py', '--verify'],
                   check=True, stdout=subprocess.DEVNULL)
    return 'local-sha256-' + digest(root / 'src/build/launch-source.sha256')


def inspect_build(build, target):
    cache = dict(re.findall(r'^([A-Za-z0-9_]+):[^=\r\n]+=(.*)$',
                            (build / 'CMakeCache.txt').read_text(encoding='utf-8'), re.M))
    if cache.get('CMAKE_GENERATOR') != 'Ninja':
        raise ValueError('Only the Ninja generator is supported')
    source = Path(cache['CMAKE_HOME_DIRECTORY'])
    revision = source_identity(source, build)
    return inspect_link(build, target, cache, revision)


def inspect_link(build, target, cache, revision):
    compiler = Path(cache['CMAKE_CXX_COMPILER']).resolve()
    identity = compiler_identity(compiler)
    ninja = cache['CMAKE_MAKE_PROGRAM']
    query = run_text([ninja, '-C', build, '-t', 'query', target])
    rule = re.search(r'^  input: (CXX_(?:SHARED|MODULE)_LIBRARY_LINKER__\S+)$', query, re.M)
    if not rule:
        raise ValueError('Unsupported target; expected a C++ shared-library link rule')
    commands = json.loads(run_text([ninja, '-C', build, '-t', 'compdb', '-x', rule.group(1)]))
    matches = [entry for entry in commands if entry['output'] == target]
    if len(matches) != 1 or Path(matches[0]['directory']).resolve() != build.resolve():
        raise ValueError('Expected exactly one link command from the selected build directory')
    return {'compiler': compiler, 'compiler_identity': identity,
            'source_revision': revision, 'command': matches[0]['command']}


def rewrite_link_arguments(arguments, target, input_handler, exported=False):
    """Accept only the options used by the qualified release DLL link rules."""
    if not re.fullmatch(r'[A-Za-z0-9_.-]+\.dll', target):
        raise ValueError('Unsupported DLL target name')
    result = []
    output_count = 0
    outputs = [target]
    position = 0
    while position < len(arguments):
        argument = arguments[position]
        if argument == '-o':
            position += 1
            expected = 'output/' + target if exported else target
            if position == len(arguments) or arguments[position] != expected:
                raise ValueError('Unsupported DLL output path')
            output_count += 1
            result.extend(['-o', 'output/' + target])
        elif argument.startswith('-Wl,--out-implib,'):
            root = '-Wl,--out-implib,' + ('output/' if exported else '')
            allowed = (target + '.a', 'lib' + target + '.a')
            if argument not in (root + name for name in allowed) or len(outputs) != 1:
                raise ValueError('Unsupported import-library output path')
            filename = argument[len(root):]
            result.append('-Wl,--out-implib,output/' + filename)
            outputs.append(filename)
        elif (argument in LINK_FLAGS or re.fullmatch(r'-l[A-Za-z0-9_+-]+', argument)
              or re.fullmatch(r'-Wl,--major-image-version,\d+,--minor-image-version,\d+', argument)):
            result.append(argument)
        elif not argument.startswith('-') and Path(argument).suffix.lower() in {'.obj', '.a', '.def'}:
            result.append(input_handler(argument))
        else:
            raise ValueError('Unsupported link argument: ' + argument)
        position += 1
    if output_count != 1 or arguments.count('-shared') != 1:
        raise ValueError('Unsupported link command; expected one shared DLL output')
    return result, outputs


def export_kit(build, target, destination):
    build, destination = Path(build).resolve(), Path(destination).resolve()
    if destination.exists():
        raise ValueError('Destination already exists: ' + str(destination))
    details = inspect_build(build, target)
    return write_kit(build, target, destination, details)


def write_kit(build, target, destination, details):
    arguments = extract_link_arguments(details['command'])
    # The build's diagnostic link map isn't an input to the DLL.
    map_argument = '-Wl,-Map,' + (build / 'runtime.map').as_posix()
    arguments = [a for a in arguments if a != map_argument]
    if not arguments or Path(arguments[0]).resolve() != details['compiler'].resolve():
        raise ValueError('Unsupported compiler command; it differs from the producing CMake compiler')
    copied_inputs = {}
    file_hashes = {}
    ffmpeg_archives = {}

    def collect_input(argument):
        original = (build / argument).resolve()
        if not original.is_file():
            raise ValueError('Missing link input: ' + argument)
        verify_archive(original)
        if original not in copied_inputs:
            filename = re.sub(r'[^A-Za-z0-9_.-]', '_', original.name)
            relative = f'inputs/{len(copied_inputs):04d}-{filename}'
            copied_inputs[original] = relative
            file_hashes[relative] = digest(original)
            if original.name in FFMPEG_ARCHIVES:
                if original.name in ffmpeg_archives:
                    raise ValueError('Ambiguous FFmpeg archive: ' + original.name)
                ffmpeg_archives[original.name] = relative
        return copied_inputs[original]

    rewritten, outputs = rewrite_link_arguments(arguments[1:], target, collect_input)
    if not ffmpeg_archives:
        raise ValueError('No explicit FFmpeg archives in the link rule')
    manifest = {'format': 1, 'target': target, 'source_revision': details['source_revision'],
                'original_dll_sha256': digest(build / target), 'compiler': details['compiler_identity'],
                'arguments': rewritten, 'files': file_hashes, 'ffmpeg_archives': ffmpeg_archives}
    destination.mkdir(parents=True, exist_ok=False)
    (destination / 'inputs').mkdir()
    for original, relative in copied_inputs.items():
        shutil.copyfile(original, destination / relative)
        if digest(destination / relative) != file_hashes[relative]:
            raise ValueError('Link input changed while copying: ' + original.name)
    shutil.copyfile(__file__, destination / 'relink.py')
    (destination / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8')
    return manifest


def relink_kit(kit, compiler, ffmpeg_directory=None):
    kit, compiler = Path(kit).resolve(), Path(compiler).resolve()
    manifest = json.loads((kit / 'manifest.json').read_text(encoding='utf-8'))
    if manifest.get('format') != 1:
        raise ValueError('Unsupported relink manifest format')
    for relative, expected_hash in manifest['files'].items():
        if (not re.fullmatch(r'inputs/\d{4}-[A-Za-z0-9_.-]+\.(?:obj|a|def)', relative)
                or not (kit / relative).resolve().is_relative_to(kit / 'inputs')):
            raise ValueError('Invalid relink input path: ' + relative)
        if not (kit / relative).is_file() or digest(kit / relative) != expected_hash:
            raise ValueError('Missing or corrupt relink input: ' + relative)
        verify_archive(kit / relative)

    def verified_input(argument):
        if argument not in manifest['files']:
            raise ValueError('Unlisted relink input: ' + argument)
        return argument

    arguments, outputs = rewrite_link_arguments(manifest['arguments'], manifest['target'],
                                               verified_input, exported=True)
    expected_ffmpeg = {}
    for filename in FFMPEG_ARCHIVES:
        matches = [relative for relative in manifest['files'] if relative.endswith('-' + filename)]
        if len(matches) > 1:
            raise ValueError('Ambiguous FFmpeg archive: ' + filename)
        if matches:
            expected_ffmpeg[filename] = matches[0]
    if not expected_ffmpeg or manifest['ffmpeg_archives'] != expected_ffmpeg:
        raise ValueError('FFmpeg archive metadata must identify every copied FFmpeg archive')
    if (kit / 'output').exists():
        raise ValueError('Relink output already exists; use a fresh copy of the kit')
    replacements = {}
    for filename, relative in manifest['ffmpeg_archives'].items():
        if filename not in FFMPEG_ARCHIVES or relative not in manifest['files'] or relative not in arguments:
            raise ValueError('Invalid FFmpeg replacement entry')
        if ffmpeg_directory is not None:
            replacement = Path(ffmpeg_directory) / filename
            if not replacement.is_file():
                raise ValueError('Missing FFmpeg replacement: ' + filename)
            verify_archive(replacement)
            replacements[filename] = digest(replacement)
    if compiler_identity(compiler) != manifest['compiler']:
        raise ValueError('The supplied compiler does not match the producing compiler identity')
    (kit / 'output').mkdir()
    if replacements:
        (kit / 'output/ffmpeg').mkdir()
        for filename, expected_hash in replacements.items():
            relative = 'output/ffmpeg/' + filename
            shutil.copyfile(Path(ffmpeg_directory) / filename, kit / relative)
            if digest(kit / relative) != expected_hash:
                raise ValueError('FFmpeg replacement changed while copying: ' + filename)
            arguments = [relative if argument == manifest['ffmpeg_archives'][filename] else argument
                         for argument in arguments]
    environment = dict(os.environ)
    environment['PATH'] = str(compiler.parent) + os.pathsep + environment.get('PATH', '')
    # MinGW derives the default PE image base from the exact -o argument.
    # Keep the original basename and resolve the verified inputs from output/.
    def relative_to_output(arg):
        if arg.startswith('inputs/') and arg.endswith('.dll.a'):
            # GNU ld sorts PE import descriptors by archive path. An input
            # starting with ../ would move the runtime before system DLLs.
            local = Path('imports') / Path(arg).name
            target = kit / 'output' / local
            target.parent.mkdir(exist_ok=True)
            shutil.copyfile(kit / arg, target)
            if digest(target) != manifest['files'][arg]:
                raise ValueError('Import archive changed during relink')
            return local.as_posix()
        if arg.startswith('inputs/'):
            return '../' + arg
        if arg.startswith('-Wl,--out-implib,output/'):
            return '-Wl,--out-implib,' + arg.split('/')[-1]
        return arg.removeprefix('output/')
    command = [str(compiler), *map(relative_to_output, arguments)]
    subprocess.run(command, cwd=kit / 'output', env=environment, check=True, shell=False)
    result = {'compiler': manifest['compiler'], 'ffmpeg_replacements': replacements,
              'files': {filename: digest(kit / 'output' / filename) for filename in outputs}}
    (kit / 'output/relink-result.json').write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='action', required=True)
    export = commands.add_parser('export', help='Copy explicit inputs from a completed, clean-source build')
    export.add_argument('--build', required=True, type=Path)
    export.add_argument('--target', required=True)
    export.add_argument('--destination', required=True, type=Path)
    link = commands.add_parser('relink', help='Relink without the original sources or build tree')
    link.add_argument('--kit', type=Path, default=Path(__file__).resolve().parent)
    link.add_argument('--compiler', type=Path, required=True)
    link.add_argument('--ffmpeg-directory', type=Path)
    options = parser.parse_args()
    try:
        if options.action == 'export':
            manifest = export_kit(options.build, options.target, options.destination)
            print(f"Exported {len(manifest['files'])} inputs for {manifest['target']}")
        else:
            print(json.dumps(relink_kit(options.kit, options.compiler, options.ffmpeg_directory), indent=2))
    except (ValueError, OSError, KeyError, subprocess.CalledProcessError) as error:
        parser.exit(1, str(error) + '\n')


if __name__ == '__main__':
    main()
