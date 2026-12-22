"""Collect a private source-and-build evidence kit without Git history or downloads."""
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
import subprocess
import tarfile


def file_sha256(path):
    digest = hashlib.sha256()
    with path.open('rb') as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b''):
            digest.update(chunk)
    return digest.hexdigest()


def command_output(arguments, directory=None):
    result = subprocess.run([str(argument) for argument in arguments], cwd=directory,
                            capture_output=True, text=True)
    if result.returncode:
        raise ValueError(f'{Path(arguments[0]).name} failed: {result.stderr.strip()}')
    return result.stdout.strip()


def check_project(repository, revision):
    if not re.fullmatch('[0-9a-f]{40}', revision):
        raise ValueError('Project revision must be a complete immutable Git commit')
    current = command_output(['git', '-C', repository, 'rev-parse', 'HEAD'])
    if current != revision:
        raise ValueError(f'Project revision differs from requested revision: {repository}')
    if command_output(['git', '-C', repository, 'status', '--porcelain', '--untracked-files=no']):
        raise ValueError(f'Project has tracked changes: {repository}')
    entries = command_output(['git', '-C', repository, 'ls-files', '--stage'])
    if any(entry.startswith('160000 ') for entry in entries.splitlines()):
        raise ValueError('Project submodules require a separate reviewed source inventory')


def archive_project(repository, revision, destination, prefix):
    command_output(['git', '-C', repository, '-c', 'core.autocrlf=false', 'archive', '--format=tar',
                    f'--prefix={prefix}/', f'--output={destination}', revision])


def relative_member(name):
    relative = PurePosixPath(name)
    if relative.is_absolute() or '..' in relative.parts or '\\' in name or ':' in name:
        raise ValueError(f'Unsafe archive/package path: {name}')
    return relative


def archive_files(archive):
    """Yield regular source files below the archive's single top-level directory."""
    root_name = None
    seen = set()
    for member in archive:
        path = relative_member(member.name)
        if not path.parts:
            continue
        if root_name is None:
            root_name = path.parts[0]
        if path.parts[0] != root_name:
            raise ValueError('Source archive must have one top-level directory')
        if member.isdir():
            continue
        if not member.isfile() or len(path.parts) < 2:
            raise ValueError(f'Unsupported source archive member: {member.name}')
        relative = PurePosixPath(*path.parts[1:]).as_posix()
        if relative in seen:
            raise ValueError(f'Duplicate source archive member: {relative}')
        seen.add(relative)
        yield relative, member


def verify_archive(archive_path, expected_hash, source_directory=None):
    if not re.fullmatch('[0-9a-f]{64}', expected_hash) or file_sha256(archive_path) != expected_hash:
        raise ValueError(f'Archive SHA-256 mismatch: {archive_path.name}')
    if source_directory is None:
        return 0
    archived_paths = set()
    with tarfile.open(archive_path, 'r:*') as archive:
        for relative, member in archive_files(archive):
            archived_paths.add(relative)
            actual = source_directory / relative
            if actual.is_symlink() or not actual.is_file():
                raise ValueError(f'Extracted source differs: {relative}')
            expected = hashlib.sha256(archive.extractfile(member).read()).hexdigest()
            if file_sha256(actual) != expected:
                raise ValueError(f'Extracted source differs: {relative}')
    actual_paths = {path.relative_to(source_directory).as_posix()
                    for path in source_directory.rglob('*') if path.is_file()}
    if actual_paths != archived_paths:
        raise ValueError('Extracted source contains unrecorded files')
    return len(archived_paths)


# Map CMake's actual dependency producers to the reviewed x86-64 gitlinks.
DYNARMIC_MODULES = {
    'externals/fmt': 'FMT', 'externals/mcl': 'mcl', 'externals/robin-map': 'tsl-robin-map',
    'externals/xbyak': 'xbyak', 'externals/zycore': 'Zycore', 'externals/zydis': 'Zydis',
}
DYNARMIC_NOTICES = (
    'DYNARMIC-LICENSE.txt', 'DYNARMIC-FMT-LICENSE.txt', 'DYNARMIC-MCL-LICENSE.txt',
    'DYNARMIC-ROBIN-MAP-LICENSE.txt', 'DYNARMIC-XBYAK-COPYRIGHT.txt',
    'DYNARMIC-ZYCORE-LICENSE.txt', 'DYNARMIC-ZYDIS-LICENSE.txt',
)


def verified_dynarmic(cache, recipe):
    """Bind the full runtime's configured source directories to the engine's Git tree."""
    options = ['KIKI_REQUIRE_FULL_RUNTIME', 'KIKI_ENABLE_DYNARMIC']
    frontends = cache.get('DYNARMIC_FRONTENDS')
    if frontends == 'A32' and cache.get('KIKI_BUILD_ID','').startswith('public-A32-'+cache.get('KIKI_DYNARMIC_REVISION','')+'-'):
        options = []
    if frontends == 'A32':
        # Only the A32 build's own Dynarmic settings, and no extra decoder sources.
        dynarmic = {key for key in cache if key.startswith(('KIKI_DYNARMIC', 'KIKI_ENABLE_DYNARMIC'))}
        if dynarmic - {'KIKI_DYNARMIC_REVISION', 'KIKI_ENABLE_DYNARMIC'} or 'WebP_SOURCE_DIR' in cache:
            raise ValueError('Unexpected extra CPU or decoder settings for ARMHF')
        indent = ''
    else:
        raise ValueError('Unsupported Dynarmic frontend set')
    for option in options:
        if cache.get(option) != 'ON':
            raise ValueError(f'Runtime build requires {option}=ON')
    if cache.get('KIKI_ENABLE_UNICORN') == 'ON' or cache.get('KIKI_DYNARMIC_CANDIDATE_COMMIT'):
        raise ValueError('Unexpected CPU backend or development override')
    revision = pinned_value(r'^' + indent + r'set\(KIKI_DYNARMIC_COMMIT ([0-9a-f]{40})\)$',
                            recipe, 'Dynarmic pin')
    if revision != cache.get('KIKI_DYNARMIC_REVISION'):
        raise ValueError('Dynarmic source pin differs from the selected runtime')
    modules = pinned_value(r'set\(KIKI_DYNARMIC_SUBMODULES\s+([^)]+)\)', recipe, 'Dynarmic inputs').split()
    if sorted(modules) != sorted(DYNARMIC_MODULES):
        raise ValueError('Unexpected Dynarmic submodule inventory')

    def check_source(key, expected, pin):
        entry = cache.get(key + '_SOURCE_DIR')
        if not entry or Path(entry).resolve() != expected or not (expected / '.git').exists():
            raise ValueError(f'Unexpected Dynarmic source directory: {key}')
        if (command_output(['git', '-C', expected, 'rev-parse', 'HEAD']) != pin or
                command_output(['git', '-C', expected, 'status', '--porcelain', '--ignored',
                                '--untracked-files=all', '--ignore-submodules=none'])):
            raise ValueError(f'Dynarmic source is dirty or at the wrong revision: {key}')

    root = Path(cache.get('dynarmic_SOURCE_DIR', '')).resolve()
    check_source('dynarmic', root, revision)
    entries = command_output(['git', '-C', root, 'ls-tree', revision, '--', *modules])
    pins = {path: pin for pin, path in re.findall(r'^160000 commit ([0-9a-f]{40})\t(.+)$', entries, re.M)}
    if pins.keys() != DYNARMIC_MODULES.keys():
        raise ValueError('Missing Dynarmic gitlinks')
    for path, key in DYNARMIC_MODULES.items():
        check_source(key, root / path, pins[path])
    return root, {'commit': revision, 'submodules': pins}


def checked_bundle_files(bundle):
    records = {}
    for line in (bundle / 'SHA256SUMS').read_text(encoding='utf-8').splitlines():
        match = re.fullmatch(r'([0-9a-fA-F]{64})  (.+)', line)
        if not match:
            raise ValueError('Malformed package SHA256SUMS entry')
        relative = relative_member(match[2]).as_posix()
        if 'unicorn' in relative.lower():
            raise ValueError(f'Retired CPU component in package: {relative}')
        if relative in records:
            raise ValueError('Duplicate package SHA256SUMS entry')
        path = bundle / relative
        if path.is_symlink() or not path.is_file():
            raise ValueError(f'missing package input: {relative}')
        if file_sha256(path) != match[1].lower():
            raise ValueError(f'package hash mismatch: {relative}')
        records[relative] = match[1].lower()
    if not records:
        raise ValueError('Package SHA256SUMS must not be empty')
    actual_paths = {path.relative_to(bundle).as_posix()
                    for path in bundle.rglob('*') if path.is_file() and path.name != 'SHA256SUMS'}
    if actual_paths != set(records):
        raise ValueError('Package contains unrecorded files')
    return records


def verify_runtime_metadata(bundle, bundle_files, runtime, revision):
    metadata_path = bundle / 'runtime-source.json'
    if 'runtime-source.json' not in bundle_files or not metadata_path.is_file():
        raise ValueError('Missing packaged runtime metadata: runtime-source.json')
    payload = metadata_path.read_bytes()
    if hashlib.sha256(payload).hexdigest() != bundle_files['runtime-source.json']:
        raise ValueError('Packaged runtime metadata differs from the verified package hash')
    metadata = json.loads(payload)
    if not isinstance(metadata, dict) or not isinstance(metadata.get('files'), dict):
        raise ValueError('Packaged runtime metadata is missing its file identities')
    if metadata.get("runtime_abi")==4:
        dll="kiki_runtime.dll"
        if (metadata.get("local_preview") or metadata.get("kiki_revision")!=revision or
                metadata.get("sources")!={"kiki": revision} or metadata.get("channel")!="public" or metadata.get("systems")!=["spike2"] or
                metadata.get("files")!={dll:bundle_files[dll]}):
            raise ValueError("Unexpected public Windows composition")
        return metadata
    raise ValueError("Expected the composed host ABI")


def read_cache(build):
    entries = {}
    for line in (build / 'CMakeCache.txt').read_text(encoding='utf-8').splitlines():
        match = re.fullmatch(r'([^/#][^:]*):[^=]+=(.*)', line)
        if match:
            entries[match[1]] = match[2]
    return entries


def pinned_value(pattern, source, description):
    matches = re.findall(pattern, source, re.MULTILINE)
    if len(matches) != 1:
        raise ValueError(f'Expected exactly one {description}')
    return matches[0]


