"""Verify pinned archives and publish only a complete fresh dependency directory."""
import argparse
import bz2
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
import shutil
import sys
import tarfile
import tempfile
import time
import uuid
from urllib.request import urlopen


MANIFEST = Path(__file__).resolve().parents[1] / 'platforms/dependency-archives.json'


def file_sha256(path):
    digest = hashlib.sha256()
    with path.open('rb') as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b''):
            digest.update(chunk)
    return digest.hexdigest()


def verified_archive(archive_name, record, cache):
    expected_hash = record['sha256']
    if not re.fullmatch('[a-f0-9]{64}', expected_hash):
        raise ValueError('Archive requires a pinned SHA-256')
    if not record['url'].startswith('https://'):
        raise ValueError('Archive source must use HTTPS')
    archive = cache / archive_name
    if archive.exists():
        if file_sha256(archive) != expected_hash:
            raise ValueError(f'SHA-256 mismatch in cached archive: {archive}')
        return archive
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(dir=cache, prefix='download-', delete=False) as output:
            temporary = Path(output.name)
            with urlopen(record['url'], timeout=60) as response:
                shutil.copyfileobj(response, output)
        if file_sha256(temporary) != expected_hash:
            raise ValueError(f'SHA-256 mismatch in download: {archive_name}')
        temporary.replace(archive)
        return archive
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)


def extract_archive(archive, archive_format, destination, members):
    if archive_format == 'bz2':
        with bz2.open(archive, 'rb') as source, (destination / archive.stem).open('wb') as output:
            shutil.copyfileobj(source, output)
        return
    if archive_format != 'tar' or not members:
        raise ValueError('Tar archives require explicitly selected members')
    found_members = set()
    with tarfile.open(archive, 'r:*') as source:
        for member in source:
            selected = [name for name in members
                        if member.name == name or member.name.startswith(name + '/')]
            if not selected:
                continue
            relative_path = PurePosixPath(member.name)
            if relative_path.is_absolute() or '..' in relative_path.parts or '\\' in member.name:
                raise ValueError(f'Unsafe archive member: {member.name}')
            if member.isdir():
                continue
            if not member.isfile():
                raise ValueError(f'Non-regular archive member: {member.name}')
            target = destination.joinpath(*relative_path.parts)
            try:
                target.resolve().relative_to(destination.resolve())
            except ValueError:
                raise ValueError(f'Unsafe archive member: {member.name}')
            target.parent.mkdir(parents=True, exist_ok=True)
            with source.extractfile(member) as input_file, target.open('wb') as output:
                shutil.copyfileobj(input_file, output)
            found_members.update(selected)
    missing_members = set(members) - found_members
    if missing_members:
        raise ValueError('Missing archive member: ' + ', '.join(sorted(missing_members)))


def checked_dependency_path(work, name):
    if name in ('', '.', '..', 'archives') or Path(name).name != name:
        raise ValueError('Dependency destination must be one named directory below the work directory')
    destination = work / name
    if destination.is_symlink() or destination.resolve().parent != work:
        raise ValueError('Dependency destination escapes the work directory')
    return destination


def retried(action, attempts=8, delay=0.05):
    """Retry a rename or removal that Windows refuses while another handle on the files closes."""
    for attempt in range(attempts):
        try:
            return action()
        except PermissionError:
            if attempt == attempts - 1:
                raise
            time.sleep(delay * 2 ** attempt)


def discard(folder):
    """Remove an old dependency directory; a refusal is reported, not fatal."""
    try:
        retried(lambda: shutil.rmtree(folder))
    except OSError as error:
        print(f'warning: could not remove {folder.name} yet ({error}); the next run removes it', file=sys.stderr)


def stage_archive(archive_name, record, work_directory, destination_name, members):
    if Path(archive_name).name != archive_name or archive_name in ('', '.', '..'):
        raise ValueError('Archive name must be a filename')
    work = Path(work_directory).resolve()
    destination = checked_dependency_path(work, destination_name)
    cache = work / 'archives'
    if cache.is_symlink() or cache.resolve().parent != work:
        raise ValueError('Archive cache escapes the work directory')
    cache.mkdir(parents=True, exist_ok=True)
    archive = verified_archive(archive_name, record, cache)
    temporary = Path(tempfile.mkdtemp(prefix=destination_name + '.verified-', dir=work))
    try:
        extract_archive(archive, record['format'], temporary, members)
        # Hash and extraction failures leave the previous directory untouched.
        # Resolve again before recursive replacement; only this named dependency
        # may be removed, never the work directory or its archive cache.
        destination = checked_dependency_path(work, destination_name)
        # Move the old directory aside under a fresh name instead of deleting it in
        # place: Windows may still hold the deleted name while handles close.
        stale = None
        if destination.exists():
            stale = checked_dependency_path(work, f'{destination_name}.stale-{uuid.uuid4().hex}')
            retried(lambda: destination.replace(stale))
        try:
            retried(lambda: temporary.replace(destination))
        except BaseException:
            if stale is not None and not destination.exists():
                retried(lambda: stale.replace(destination))
            raise
        # Invariants: a backup (<name>.stale-*) is deleted only here, after this run
        # installed a verified directory; until then it may be the only copy, for
        # example when an earlier swap and its rollback both failed. Deleting it is
        # cleanup, so a refusal only warns.
        for backup in work.glob(f'{destination_name}.stale-*'):
            if backup.is_dir() and not backup.is_symlink() and backup.resolve().parent == work:
                discard(backup)
    finally:
        if temporary.exists():
            if temporary.resolve().parent != work:
                raise ValueError('Temporary dependency directory escapes the work directory')
            shutil.rmtree(temporary)
    return destination


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--archive', required=True)
    parser.add_argument('--work-dir', type=Path, required=True)
    parser.add_argument('--destination', required=True)
    parser.add_argument('--member', action='append', default=[])
    arguments = parser.parse_args()
    records = json.loads(MANIFEST.read_text(encoding='utf-8'))
    if arguments.archive not in records:
        parser.error('Archive has no reviewed checksum: ' + arguments.archive)
    try:
        destination = stage_archive(arguments.archive, records[arguments.archive],
            arguments.work_dir, arguments.destination, arguments.member)
    except (OSError, ValueError, tarfile.TarError) as error:
        parser.exit(1, f'error: {error}\n')
    print(f'Verified {arguments.archive} -> {destination}')


if __name__ == '__main__':
    main()
