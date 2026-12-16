#!/usr/bin/env python3
"""Fetch the dependencies in build/deps.py into dep/, exactly as build/deps.lock pins them."""
import argparse
import hashlib
import json
import os
import re
import shutil
import sys
import tarfile
import time
import urllib.parse
import urllib.request
import zipfile
from pathlib import Path, PurePosixPath
from typing import NamedTuple

import deps

STAMP = '.bq-dep'
CACHE = '.cache'
LAST_CHECK = 'last-release-check'
CHECK_INTERVAL = 24 * 60 * 60
BUILD_DIR = Path(__file__).resolve().parent
DEFAULT_DEP_DIR = BUILD_DIR.parent / 'dep'
DEFAULT_LOCK = BUILD_DIR / 'deps.lock'


class FetchError(Exception):
    pass


def say(message):
    print(message, flush=True)


def install(dependencies, lock, dep_dir, force=False, log=say):
    dep_dir = Path(dep_dir)
    for dependency in dependencies:
        if dependency.manual:
            location = deps.locate(dependency, dep_dir, os.environ)
            if location:
                log(f'{dependency.name}: found in {location.origin}')
            else:
                log(f'{dependency.name}: not found; {dependency.manual}')
            continue
        if dependency.name not in lock:
            raise FetchError(f'{dependency.name}: no entry in build/deps.lock')
        entry = lock[dependency.name]
        label = f'{dependency.name} {entry["version"]}'
        target = dep_dir / dependency.name
        stamp = stamp_for(dependency, entry)
        if target.exists() and not force:
            current = read_stamp(target)
            if current is None:
                log(f'{dependency.name}: dep/{dependency.name} has no {STAMP} stamp; '
                    'leaving your copy alone (use --force to replace it)')
                continue
            if current == stamp:
                log(f'{label}: up to date')
                continue
        archive = cached_archive(dependency, entry, dep_dir / CACHE,
                                 log=lambda message, label=label: log(f'{label}: {message}'))
        staging = dep_dir / CACHE / f'{dependency.name}.tmp'
        log(f'{label}: extracting {archive.name}')
        extract(dependency, archive, staging)
        write_stamp(staging, stamp)
        if target.exists():
            shutil.rmtree(target)
        staging.replace(target)
        log(f'{label}: installed in dep/{dependency.name}')


BENCHMARK_DATA = 'benchmark-data'
BOOST_JSON_DATA = 'libs/json/bench/data'
BOOST_LICENSE = 'LICENSE_1_0.txt'

BENCHMARK_DATA_README = """\
# Benchmark data

The input folder of the `benchmark` program. The program scans this folder recursively;
sub-folders exist only for attribution and management, and all inputs are equal.

## Input rule

For each stem in a folder, the source is the existing file of the highest priority among
`bqd` > `bqz` > `msgpack` > `cbor` > `bson` > `json` > `xml`. Every missing measured format,
including `<stem>.json.lz4` and `<stem>.msgpack.lz4`, is made from the source through the
Document and written next to it as `<stem>.<ext>`. An existing file is used as it is; to make it
again, delete it. The lz4 variants are never sources. `.md` and license files are ignored; other
unknown extensions are ignored and named in one note line.
"""

BOOST_JSON_README = """\
# Boost.JSON benchmark data

The `.json` files in this folder are the original files from Boost {version},
`{data}/`, unchanged. They are distributed under the Boost Software License 1.0
(`{license}`).
"""


def install_benchmark_data(dep_dir, lock, log=say):
    """Copy the Boost.JSON data from dep/boost into dep/benchmark-data; keep existing files."""
    dep_dir = Path(dep_dir)
    boost = dep_dir / 'boost'
    source = boost / BOOST_JSON_DATA
    if not source.is_dir():
        log(f'benchmark data: dep/boost/{BOOST_JSON_DATA} not found; '
            'Boost.JSON data not copied')
        return
    data = dep_dir / BENCHMARK_DATA
    target = data / 'boost-json'
    target.mkdir(parents=True, exist_ok=True)
    write_new(data / 'README.md', BENCHMARK_DATA_README)
    for file in sorted(source.glob('*.json')):
        copy_new(file, target / file.name)
    copy_new(boost / BOOST_LICENSE, target / BOOST_LICENSE)
    write_new(target / 'README.md', BOOST_JSON_README.format(
        version=lock['boost']['version'], data=BOOST_JSON_DATA, license=BOOST_LICENSE))
    log(f'benchmark data: Boost.JSON data in dep/{BENCHMARK_DATA}/boost-json')


def copy_new(source, destination):
    if source.is_file() and not destination.exists():
        shutil.copyfile(source, destination)


def write_new(path, text):
    if not path.exists():
        path.write_text(text, encoding='utf-8')


def stamp_for(dependency, entry):
    return {'name': dependency.name, 'version': entry['version'], 'url': entry['url'],
            'sha256': entry['sha256'], 'include': list(dependency.include),
            'file_name': dependency.file_name}


def read_stamp(folder):
    try:
        return json.loads((folder / STAMP).read_text(encoding='utf-8'))
    except FileNotFoundError:
        return None
    except ValueError:
        return {}


def write_stamp(folder, stamp):
    (folder / STAMP).write_text(json.dumps(stamp, indent=2) + '\n', encoding='utf-8')


def cached_archive(dependency, entry, cache, log=say):
    path = cache_path(entry['url'], cache)
    if path.is_file() and sha256(path) == entry['sha256']:
        log(f'using {path.name} from dep/{CACHE}')
        return path
    log(f'downloading {entry["url"]}')
    partial = download(dependency, entry['url'], path)
    actual = sha256(partial)
    if actual != entry['sha256']:
        partial.unlink()
        raise FetchError(
            f'{dependency.name}: sha256 mismatch for {entry["url"]}\n'
            f'  lock:       {entry["sha256"]}\n  downloaded: {actual}\n'
            'The archive changed upstream. Check the release, then update build/deps.lock.')
    partial.replace(path)
    return path


def cache_path(url, cache):
    return cache / PurePosixPath(urllib.parse.urlparse(url).path).name


def download(dependency, url, path, progress_stream=None):
    """Download to `path`.part and return that path."""
    path.parent.mkdir(parents=True, exist_ok=True)
    partial = path.with_name(path.name + '.part')
    progress = ProgressLine(progress_stream or sys.stderr)
    try:
        with urllib.request.urlopen(url) as response, open(partial, 'wb') as out:
            total = int(response.headers.get('Content-Length') or 0)
            received = 0
            for block in iter(lambda: response.read(1 << 16), b''):
                out.write(block)
                received += len(block)
                progress.show(received, total)
    except OSError as error:
        partial.unlink(missing_ok=True)
        raise FetchError(f'{dependency.name}: cannot download {url}: {error}') from error
    finally:
        progress.close()
    return partial


class ProgressLine:
    """One self-overwriting line of download progress; silent unless `stream` is a terminal."""
    INTERVAL = 0.2

    def __init__(self, stream):
        self.stream = stream
        self.enabled = stream.isatty()
        self.shown = False
        self.last = 0.0

    def show(self, received, total):
        now = time.monotonic()
        if not self.enabled or (now - self.last < self.INTERVAL and received != total):
            return
        self.last = now
        line = f'  {received / 1e6:.1f} MB'
        if total:
            line += f' of {total / 1e6:.1f} MB ({100 * received // total}%)'
        self.stream.write(f'\r{line:<40}')
        self.stream.flush()
        self.shown = True

    def close(self):
        if self.shown:
            self.stream.write('\n')
            self.stream.flush()


def sha256(path):
    digest = hashlib.sha256()
    with open(path, 'rb') as file:
        for block in iter(lambda: file.read(1 << 20), b''):
            digest.update(block)
    return digest.hexdigest()


def extract(dependency, archive, staging):
    if staging.exists():
        shutil.rmtree(staging)
    staging.mkdir(parents=True)
    try:
        if dependency.file_name:
            shutil.copyfile(archive, staging / dependency.file_name)
        else:
            for relative, open_member in archive_files(archive, dependency.strip_top):
                if safe(relative) and selected(relative, dependency.include):
                    destination = staging.joinpath(*relative.parts)
                    destination.parent.mkdir(parents=True, exist_ok=True)
                    with open_member() as source, open(destination, 'wb') as out:
                        shutil.copyfileobj(source, out)
        if not (staging / dependency.probe).is_file():
            raise FetchError(f'{dependency.name}: {archive.name} has no {dependency.probe} '
                             'after extraction; check the extract filter in build/deps.py')
    except BaseException:
        shutil.rmtree(staging, ignore_errors=True)
        raise


def archive_files(archive, strip):
    """Yield (path, opener) for each regular file, without the top folder if `strip`."""
    path = strip_top if strip else PurePosixPath
    if zipfile.is_zipfile(archive):
        with zipfile.ZipFile(archive) as zip_archive:
            for info in zip_archive.infolist():
                if not info.is_dir() and not is_zip_symlink(info):
                    yield path(info.filename), lambda info=info: zip_archive.open(info)
    else:
        with tarfile.open(archive) as tar:
            for member in tar:
                if member.isfile():
                    yield path(member.name), lambda member=member: tar.extractfile(member)


def is_zip_symlink(info):
    return (info.external_attr >> 16) & 0o170000 == 0o120000


def strip_top(name):
    return PurePosixPath(*PurePosixPath(name).parts[1:])


def safe(relative):
    return bool(relative.parts) and not relative.is_absolute() and '..' not in relative.parts \
        and ':' not in relative.parts[0]


def selected(relative, include):
    text = relative.as_posix()
    return any(pattern == '**' or
               (text.startswith(pattern[:-2]) if pattern.endswith('/**') else text == pattern)
               for pattern in include)


class Release(NamedTuple):
    version: str
    url: str


def newest_release(dependency, releases):
    """The newest release whose tag matches the tag regex and that has a matching asset."""
    candidates = []
    for release in releases:
        match = re.match(dependency.tag_regex, release['tag_name'])
        if not match:
            continue
        urls = [asset['browser_download_url'] for asset in release.get('assets', ())
                if re.match(dependency.asset, asset['name'])]
        if urls:
            version = '.'.join(g for g in match.groups() if g and not g.startswith('-')) + \
                ''.join(g for g in match.groups() if g and g.startswith('-'))
            candidates.append(Release(version, urls[0]))
    return max(candidates, key=lambda r: version_key(r.version), default=None)


def version_key(version):
    return tuple(int(number) for number in re.findall(r'\d+', version))


def newer_releases(dependencies, lock, list_releases):
    """(dependency, locked version, newer release) for each library dependency behind upstream."""
    newer = []
    for dependency in dependencies:
        if not dependency.repository:
            continue
        locked = lock[dependency.name]['version']
        latest = newest_release(dependency, list_releases(dependency.repository))
        if latest and version_key(latest.version) > version_key(locked):
            newer.append((dependency, locked, latest))
    return newer


def github_releases(repository, timeout=30):
    request = urllib.request.Request(
        f'https://api.github.com/repos/{repository}/releases?per_page=100',
        headers={'Accept': 'application/vnd.github+json'})
    with urllib.request.urlopen(request, timeout=timeout) as response:
        return json.load(response)


def update(dependencies, lock, cache, list_releases, log=say):
    """Move each library dependency in `lock` to its newest release; return the new lock."""
    lock = dict(lock)
    try:
        newer = newer_releases(dependencies, lock, list_releases)
    except OSError as error:
        raise FetchError(f'cannot list releases: {error}') from error
    for dependency, locked, latest in newer:
        path = cache_path(latest.url, cache)
        log(f'{dependency.name} {latest.version}: downloading {latest.url}')
        download(dependency, latest.url, path).replace(path)
        lock[dependency.name] = {'version': latest.version, 'url': latest.url,
                                 'sha256': sha256(path)}
        log(f'{dependency.name}: {locked} -> {latest.version}')
    return lock


def daily_check(manifest, lock_path, cache, list_releases=github_releases, now=None):
    """At most once a day, a one-line note about newer library releases; None otherwise.

    A failed check (offline, rate limit) also counts as the day's check and gives None.
    """
    now = time.time() if now is None else now
    stamp = Path(cache) / LAST_CHECK
    try:
        if now - float(stamp.read_text(encoding='utf-8')) < CHECK_INTERVAL:
            return None
    except (OSError, ValueError):
        pass
    try:
        stamp.parent.mkdir(parents=True, exist_ok=True)
        stamp.write_text(f'{now}\n', encoding='utf-8')
        newer = newer_releases(select(manifest, {deps.LIBRARY}), load_lock(lock_path),
                               list_releases)
    except (OSError, ValueError, KeyError):
        return None
    if not newer:
        return None
    releases = ', '.join(f'{d.name} {latest.version} (lock {locked})'
                         for d, locked, latest in newer)
    return f'newer releases: {releases}; run `python build/fetch.py --update`'


def load_lock(path):
    with open(path, encoding='utf-8') as file:
        return json.load(file)


def save_lock(path, lock):
    Path(path).write_text(json.dumps(lock, indent=2) + '\n', encoding='utf-8')


def select(manifest, groups):
    return [dependency for dependency in manifest if dependency.group in groups]


def check(dependencies, lock, list_releases):
    try:
        newer = newer_releases(dependencies, lock, list_releases)
    except OSError as error:
        raise FetchError(f'cannot list releases: {error}') from error
    for dependency, locked, latest in newer:
        print(f'{dependency.name}: {latest.version} (lock {locked})')
    if newer:
        print('Run `python build/fetch.py --update` to move the lock to these releases.')
    else:
        print('Every library dependency is at its newest release.')
    return 0


# The boolean options, also accepted by `scons fetch`.
FLAGS = (
    ('--tests', 'also fetch the test corpora'),
    ('--benchmark', 'also fetch the benchmark baselines and data'),
    ('--all', 'fetch every dependency'),
    ('--check', 'list newer library releases; change nothing'),
    ('--update', 'move the library dependencies in the lock to their newest releases; '
                 'install nothing'),
    ('--force', 'also replace dep folders without a stamp (your own copies)'),
)


def main(argv=None, manifest=deps.MANIFEST, list_releases=github_releases):
    parser = argparse.ArgumentParser(
        description='Fetch the dependencies into dep/ as build/deps.lock pins them. '
                    'By default only the library dependencies.')
    for flag, description in FLAGS:
        parser.add_argument(flag, action='store_true', help=description)
    parser.add_argument('--dep-dir', type=Path, default=DEFAULT_DEP_DIR, help=argparse.SUPPRESS)
    parser.add_argument('--lock', type=Path, default=DEFAULT_LOCK, help=argparse.SUPPRESS)
    options = parser.parse_args(argv)

    groups = {deps.LIBRARY}
    if options.tests or options.all:
        groups.add(deps.TESTS)
    if options.benchmark or options.all:
        groups.add(deps.BENCHMARK)
    try:
        if options.check:
            return check(select(manifest, {deps.LIBRARY}), load_lock(options.lock),
                         list_releases)
        lock = load_lock(options.lock)
        if options.update:
            updated = update(select(manifest, {deps.LIBRARY}), lock,
                             Path(options.dep_dir) / CACHE, list_releases)
            if updated != lock:
                save_lock(options.lock, updated)
            return 0
        install(select(manifest, groups), lock, options.dep_dir, force=options.force)
        if deps.BENCHMARK in groups:
            install_benchmark_data(options.dep_dir, lock)
    except FetchError as error:
        print(f'fetch: error: {error}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
