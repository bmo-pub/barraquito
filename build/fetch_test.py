import contextlib
import hashlib
import io
import json
import re
import tarfile
import tempfile
import unittest
import zipfile
from pathlib import Path, PurePosixPath

import deps
import fetch


def make_tar(path, files, top='pkg-1.0'):
    with tarfile.open(path, 'w:gz') as archive:
        for name, data in files.items():
            info = tarfile.TarInfo(f'{top}/{name}')
            info.size = len(data)
            archive.addfile(info, io.BytesIO(data))


def lock_entry(path, version='1.0'):
    return {'version': version, 'url': Path(path).as_uri(),
            'sha256': hashlib.sha256(Path(path).read_bytes()).hexdigest()}


class FetchTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.upstream = self.root / 'upstream'
        self.upstream.mkdir()
        self.dep = self.root / 'dep'
        self.messages = []
        self.pkg = deps.Dependency(name='pkg', group=deps.LIBRARY, probe='include/pkg.h',
                                   env_var='BQ_PKG_ROOT', include=('include/**', 'LICENSE'))
        self.archive = self.upstream / 'pkg-1.0.tar.gz'
        make_tar(self.archive, {'include/pkg.h': b'pkg', 'include/sub/x.h': b'x',
                                'LICENSE': b'license', 'docs/manual.txt': b'manual'})

    def install(self, dependencies, lock, force=False):
        fetch.install(dependencies, lock, self.dep, force=force, log=self.messages.append)

    def test_installs_filtered_archive_without_top_folder_and_keeps_it_in_cache(self):
        self.install([self.pkg], {'pkg': lock_entry(self.archive)})

        target = self.dep / 'pkg'
        self.assertEqual((target / 'include/pkg.h').read_bytes(), b'pkg')
        self.assertEqual((target / 'include/sub/x.h').read_bytes(), b'x')
        self.assertEqual((target / 'LICENSE').read_bytes(), b'license')
        self.assertFalse((target / 'docs').exists())
        self.assertTrue((target / '.bq-dep').is_file())
        self.assertEqual((self.dep / '.cache/pkg-1.0.tar.gz').read_bytes(),
                         self.archive.read_bytes())

    def test_hash_mismatch_stops_and_says_the_archive_changed_upstream(self):
        entry = lock_entry(self.archive)
        entry['sha256'] = '0' * 64

        with self.assertRaisesRegex(fetch.FetchError, 'changed upstream'):
            self.install([self.pkg], {'pkg': entry})
        self.assertFalse((self.dep / 'pkg').exists())
        self.assertFalse((self.dep / '.cache/pkg-1.0.tar.gz').exists())

    def test_reports_each_step_of_an_install(self):
        lock = {'pkg': lock_entry(self.archive)}
        self.install([self.pkg], lock)
        self.assertEqual(self.messages, [
            f'pkg 1.0: downloading {lock["pkg"]["url"]}',
            'pkg 1.0: extracting pkg-1.0.tar.gz',
            'pkg 1.0: installed in dep/pkg'])

        self.messages.clear()
        (self.dep / 'pkg/.bq-dep').unlink()
        self.install([self.pkg], lock, force=True)
        self.assertEqual(self.messages[0], 'pkg 1.0: using pkg-1.0.tar.gz from dep/.cache')

    def test_same_stamp_skips(self):
        lock = {'pkg': lock_entry(self.archive)}
        self.install([self.pkg], lock)
        (self.dep / 'pkg/include/pkg.h').write_bytes(b'local edit')
        self.archive.unlink()

        self.install([self.pkg], lock)

        self.assertEqual((self.dep / 'pkg/include/pkg.h').read_bytes(), b'local edit')

    def test_different_stamp_reextracts_from_the_cache(self):
        lock = {'pkg': lock_entry(self.archive)}
        self.install([self.pkg], lock)
        self.archive.unlink()
        wider = deps.Dependency(name='pkg', group=deps.LIBRARY, probe='include/pkg.h',
                                env_var='BQ_PKG_ROOT', include=('include/**', 'docs/**'))

        self.install([wider], lock)

        self.assertEqual((self.dep / 'pkg/docs/manual.txt').read_bytes(), b'manual')
        self.assertFalse((self.dep / 'pkg/LICENSE').exists())

    def test_folder_without_stamp_is_a_user_override(self):
        override = self.dep / 'pkg'
        override.mkdir(parents=True)
        (override / 'mine.h').write_bytes(b'mine')

        self.install([self.pkg], {'pkg': lock_entry(self.archive)})

        self.assertEqual(sorted(p.name for p in override.iterdir()), ['mine.h'])
        self.assertTrue(any('pkg' in m and '--force' in m for m in self.messages))

    def test_force_replaces_a_user_override(self):
        override = self.dep / 'pkg'
        override.mkdir(parents=True)
        (override / 'mine.h').write_bytes(b'mine')

        self.install([self.pkg], {'pkg': lock_entry(self.archive)}, force=True)

        self.assertFalse((override / 'mine.h').exists())
        self.assertEqual((override / 'include/pkg.h').read_bytes(), b'pkg')

    def test_single_file_asset_is_installed_under_its_file_name(self):
        header = self.upstream / 'one.v2.0.hpp'
        header.write_bytes(b'header')
        one = deps.Dependency(name='one', group=deps.LIBRARY, probe='one.hpp',
                              env_var='BQ_ONE_ROOT', file_name='one.hpp')

        self.install([one], {'one': lock_entry(header, '2.0')})

        self.assertEqual((self.dep / 'one/one.hpp').read_bytes(), b'header')
        self.assertTrue((self.dep / 'one/.bq-dep').is_file())

    def test_zip_archive(self):
        archive = self.upstream / 'pkg-1.0.zip'
        with zipfile.ZipFile(archive, 'w') as out:
            out.writestr('pkg-1.0/include/pkg.h', b'pkg')
            out.writestr('pkg-1.0/docs/manual.txt', b'manual')

        self.install([self.pkg], {'pkg': lock_entry(archive)})

        self.assertEqual((self.dep / 'pkg/include/pkg.h').read_bytes(), b'pkg')
        self.assertFalse((self.dep / 'pkg/docs').exists())

    def test_links_and_escaping_entries_are_not_extracted(self):
        archive = self.upstream / 'evil.tar.gz'
        with tarfile.open(archive, 'w:gz') as out:
            for name, data in {'pkg/include/pkg.h': b'pkg', 'pkg/include/../../x.h': b'x'}.items():
                info = tarfile.TarInfo(name)
                info.size = len(data)
                out.addfile(info, io.BytesIO(data))
            link = tarfile.TarInfo('pkg/include/link.h')
            link.type = tarfile.SYMTYPE
            link.linkname = '/etc/passwd'
            out.addfile(link)

        self.install([self.pkg], {'pkg': lock_entry(archive)})

        self.assertEqual(sorted(p.name for p in (self.dep / 'pkg/include').iterdir()), ['pkg.h'])
        self.assertEqual(list(self.dep.rglob('x.h')), [])

    def test_entry_can_keep_the_top_folder(self):
        suite = deps.Dependency(name='suite', group=deps.TESTS, probe='xmlconf/xmlconf.xml',
                                env_var='BQ_SUITE_ROOT', include=('xmlconf/**',), strip_top=False)
        archive = self.upstream / 'suite.tar.gz'
        make_tar(archive, {'xmlconf.xml': b'conf', 'ibm/a.xml': b'a'}, top='xmlconf')

        self.install([suite], {'suite': lock_entry(archive)})

        self.assertEqual((self.dep / 'suite/xmlconf/xmlconf.xml').read_bytes(), b'conf')
        self.assertEqual((self.dep / 'suite/xmlconf/ibm/a.xml').read_bytes(), b'a')

    def test_double_star_keeps_every_file(self):
        everything = deps.Dependency(name='all', group=deps.TESTS, probe='include/pkg.h',
                                     env_var='BQ_ALL_ROOT', include=('**',))

        self.install([everything], {'all': lock_entry(self.archive)})

        self.assertEqual((self.dep / 'all/docs/manual.txt').read_bytes(), b'manual')
        self.assertEqual((self.dep / 'all/LICENSE').read_bytes(), b'license')

    def test_missing_probe_fails_and_leaves_no_folder(self):
        wrong = deps.Dependency(name='pkg', group=deps.LIBRARY, probe='include/other.h',
                                env_var='BQ_PKG_ROOT', include=('include/**',))

        with self.assertRaisesRegex(fetch.FetchError, 'include/other.h'):
            self.install([wrong], {'pkg': lock_entry(self.archive)})
        self.assertFalse((self.dep / 'pkg').exists())


class CommandTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.dep = self.root / 'dep'
        self.lock = self.root / 'deps.lock'
        self.manifest = (
            deps.Dependency(name='lib', group=deps.LIBRARY, probe='lib.h', env_var='BQ_LIB_ROOT',
                            file_name='lib.h'),
            deps.Dependency(name='corpus', group=deps.TESTS, probe='c.txt',
                            env_var='BQ_CORPUS_ROOT', file_name='c.txt'),
            deps.Dependency(name='baseline', group=deps.BENCHMARK, probe='b.h',
                            env_var='BQ_BASELINE_ROOT', file_name='b.h'),
        )
        entries = {}
        for dependency in self.manifest:
            source = self.root / f'{dependency.name}.src'
            source.write_bytes(dependency.name.encode())
            entries[dependency.name] = lock_entry(source)
        self.lock.write_text(json.dumps(entries), encoding='utf-8')

    def run_fetch(self, *arguments):
        output = io.StringIO()
        with contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
            code = fetch.main(['--dep-dir', str(self.dep), '--lock', str(self.lock), *arguments],
                              manifest=self.manifest)
        return code, output.getvalue()

    def installed(self):
        return sorted(p.name for p in self.dep.iterdir() if not p.name.startswith('.'))

    def test_default_group_is_library_dependencies_only(self):
        code, _ = self.run_fetch()

        self.assertEqual(code, 0)
        self.assertEqual(self.installed(), ['lib'])

    def test_group_options(self):
        self.assertEqual(self.run_fetch('--tests')[0], 0)
        self.assertEqual(self.installed(), ['corpus', 'lib'])
        self.assertEqual(self.run_fetch('--benchmark')[0], 0)
        self.assertEqual(self.installed(), ['baseline', 'corpus', 'lib'])
        self.assertEqual(self.run_fetch('--all')[0], 0)
        self.assertEqual(self.installed(), ['baseline', 'corpus', 'lib'])

    def test_missing_manual_dependency_is_not_fetched_and_the_script_says_how_to_provide_it(self):
        manual = deps.Dependency(name='engine', group=deps.TESTS, probe='Config/a.ini',
                                 env_var='BQ_ENGINE_ROOT', manual='copy Config from a checkout')
        self.manifest += (manual,)

        code, output = self.run_fetch('--tests')

        self.assertEqual(code, 0)
        self.assertEqual(self.installed(), ['corpus', 'lib'])
        self.assertIn('engine: not found; copy Config from a checkout', output)

    def test_present_manual_dependency_is_left_alone(self):
        manual = deps.Dependency(name='engine', group=deps.TESTS, probe='Config/a.ini',
                                 env_var='BQ_ENGINE_ROOT', manual='copy Config from a checkout')
        self.manifest += (manual,)
        (self.dep / 'engine/Config').mkdir(parents=True)
        (self.dep / 'engine/Config/a.ini').write_bytes(b'[a]')

        code, output = self.run_fetch('--tests')

        self.assertEqual(code, 0)
        self.assertIn('engine: found in dep/engine', output)
        self.assertNotIn('copy Config', output)
        self.assertEqual((self.dep / 'engine/Config/a.ini').read_bytes(), b'[a]')

    def test_second_run_does_nothing(self):
        self.run_fetch()
        cache = sorted(p.name for p in (self.dep / '.cache').iterdir())

        code, output = self.run_fetch()

        self.assertEqual(code, 0)
        self.assertIn('up to date', output)
        self.assertNotIn('installed', output)
        self.assertEqual(sorted(p.name for p in (self.dep / '.cache').iterdir()), cache)

    def test_hash_mismatch_exits_with_an_error(self):
        (self.root / 'lib.src').write_bytes(b'changed')

        code, output = self.run_fetch()

        self.assertEqual(code, 1)
        self.assertIn('changed upstream', output)


class BenchmarkDataTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.dep = self.root / 'dep'
        self.lock = self.root / 'deps.lock'
        self.manifest = (
            deps.Dependency(name='boost', group=deps.LIBRARY, probe='boost/version.hpp',
                            env_var='BQ_BOOST_ROOT',
                            include=('boost/**', 'libs/json/bench/data/**', 'LICENSE_1_0.txt')),
        )
        archive = self.root / 'boost-1.92.0.tar.gz'
        make_tar(archive, {'boost/version.hpp': b'version',
                           'libs/json/bench/data/canada.json': b'{"canada":1}',
                           'libs/json/bench/data/numbers.json': b'[1,2]',
                           'libs/json/test/other.json': b'{}',
                           'LICENSE_1_0.txt': b'Boost Software License'},
                 top='boost-1.92.0')
        self.lock.write_text(json.dumps({'boost': lock_entry(archive, version='1.92.0')}),
                             encoding='utf-8')
        self.data = self.dep / 'benchmark-data'
        self.boost_json = self.data / 'boost-json'

    def run_fetch(self, *arguments):
        output = io.StringIO()
        with contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
            code = fetch.main(['--dep-dir', str(self.dep), '--lock', str(self.lock), *arguments],
                              manifest=self.manifest)
        return code, output.getvalue()

    def test_benchmark_option_copies_the_boost_json_data_with_license_and_readme(self):
        code, _ = self.run_fetch('--benchmark')

        self.assertEqual(code, 0)
        self.assertEqual(sorted(p.name for p in self.boost_json.iterdir()),
                         ['LICENSE_1_0.txt', 'README.md', 'canada.json', 'numbers.json'])
        self.assertEqual((self.boost_json / 'canada.json').read_bytes(), b'{"canada":1}')
        self.assertEqual((self.boost_json / 'LICENSE_1_0.txt').read_bytes(),
                         b'Boost Software License')
        readme = (self.boost_json / 'README.md').read_text(encoding='utf-8')
        self.assertIn('Boost 1.92.0', readme)
        self.assertIn('libs/json/bench/data/', readme)
        self.assertIn('Boost Software License 1.0', readme)

    def test_benchmark_option_writes_the_input_rule_into_the_data_folder(self):
        self.run_fetch('--benchmark')

        readme = (self.data / 'README.md').read_text(encoding='utf-8')
        self.assertIn('`bqd` > `bqz` > `msgpack` > `cbor` > `bson` > `json` > `xml`', readme)
        self.assertIn('<stem>.json.lz4', readme)

    def test_all_option_also_copies_the_data(self):
        self.assertEqual(self.run_fetch('--all')[0], 0)

        self.assertTrue((self.boost_json / 'canada.json').is_file())

    def test_without_the_benchmark_option_there_is_no_data_folder(self):
        self.assertEqual(self.run_fetch('--tests')[0], 0)

        self.assertFalse(self.data.exists())

    def test_second_run_overwrites_no_existing_file(self):
        self.run_fetch('--benchmark')
        (self.boost_json / 'canada.json').write_bytes(b'edited')
        (self.boost_json / 'README.md').write_text('own readme', encoding='utf-8')
        (self.data / 'README.md').write_text('own rule', encoding='utf-8')
        (self.boost_json / 'canada.bqd').write_bytes(b'converted')

        self.assertEqual(self.run_fetch('--benchmark')[0], 0)

        self.assertEqual((self.boost_json / 'canada.json').read_bytes(), b'edited')
        self.assertEqual((self.boost_json / 'README.md').read_text(encoding='utf-8'),
                         'own readme')
        self.assertEqual((self.data / 'README.md').read_text(encoding='utf-8'), 'own rule')
        self.assertEqual((self.boost_json / 'canada.bqd').read_bytes(), b'converted')

    def test_missing_boost_json_data_is_a_note_not_an_error(self):
        (self.dep / 'boost/boost').mkdir(parents=True)
        (self.dep / 'boost/boost/version.hpp').write_bytes(b'own copy')

        code, output = self.run_fetch('--benchmark')

        self.assertEqual(code, 0)
        self.assertIn('libs/json/bench/data', output)
        self.assertFalse(self.boost_json.exists())


LIBRARY_DEPENDENCIES = [d for d in deps.MANIFEST if d.group == deps.LIBRARY]


class ManifestTest(unittest.TestCase):
    def test_lock_pins_every_library_dependency(self):
        lock = fetch.load_lock(fetch.DEFAULT_LOCK)
        library = [d.name for d in LIBRARY_DEPENDENCIES]

        self.assertEqual(sorted(library), ['boost', 'expat', 'lz4', 'rapidyaml'])
        for name in library:
            entry = lock[name]
            self.assertRegex(entry['url'], r'^https://github\.com/')
            self.assertRegex(entry['sha256'], r'^[0-9a-f]{64}$')
            self.assertTrue(entry['version'])

    def test_library_entries_have_a_github_source(self):
        for dependency in LIBRARY_DEPENDENCIES:
            with self.subTest(dependency.name):
                self.assertRegex(dependency.repository, r'^[\w.-]+/[\w.-]+$')
                self.assertTrue(dependency.env_var.startswith('BQ_'))
                re.compile(dependency.tag_regex)
                re.compile(dependency.asset)

    def test_lock_assets_match_the_manifest(self):
        lock = fetch.load_lock(fetch.DEFAULT_LOCK)
        for dependency in LIBRARY_DEPENDENCIES:
            with self.subTest(dependency.name):
                url = lock[dependency.name]['url']
                tag, asset = url.split('/releases/download/')[1].split('/')
                self.assertIn(f'github.com/{dependency.repository}/', url)
                self.assertRegex(tag, dependency.tag_regex)
                self.assertRegex(asset, dependency.asset)

    def test_boost_filter(self):
        boost = next(d for d in deps.MANIFEST if d.name == 'boost')
        self.assertEqual(boost.include,
                         ('boost/**', 'libs/program_options/src/**', 'libs/json/bench/data/**',
                          'LICENSE_1_0.txt'))


FIXED_DEPENDENCIES = [d for d in deps.MANIFEST if d.group in (deps.TESTS, deps.BENCHMARK)]
FIXED_URL = (r'^https://(github\.com/[\w.-]+/[\w.-]+/archive/([0-9a-f]{40}|refs/tags/[\w.-]+)'
             r'\.tar\.gz|www\.w3\.org/XML/Test/xmlts\d{8}\.tar\.gz)$')


class FixedSourceTest(unittest.TestCase):
    def test_corpora_and_benchmark_baselines(self):
        self.assertEqual(
            sorted((d.group, d.name) for d in FIXED_DEPENDENCIES),
            [('benchmark', 'msgpack'), ('benchmark', 'nlohmann_json'),
             ('benchmark', 'pugixml'), ('benchmark', 'rapidjson'),
             ('tests', 'JSONTestSuite'), ('tests', 'UnrealEngine'), ('tests', 'bson-corpus'),
             ('tests', 'cbor-test-vectors'), ('tests', 'csv-spectrum'),
             ('tests', 'json5-tests'), ('tests', 'json_test_data'),
             ('tests', 'msgpack-test-suite'), ('tests', 'toml-test'), ('tests', 'xmlts'),
             ('tests', 'yaml-test-suite')])

    def test_lock_pins_a_fixed_url_that_never_floats(self):
        lock = fetch.load_lock(fetch.DEFAULT_LOCK)
        for dependency in FIXED_DEPENDENCIES:
            with self.subTest(dependency.name):
                self.assertTrue(dependency.env_var.startswith('BQ_'))
                self.assertIsNone(dependency.repository)
                self.assertIsNone(dependency.tag_regex)
                if dependency.manual:
                    self.assertNotIn(dependency.name, lock)
                    continue
                entry = lock[dependency.name]
                self.assertRegex(entry['url'], FIXED_URL)
                self.assertRegex(entry['sha256'], r'^[0-9a-f]{64}$')
                self.assertTrue(entry['version'])
                self.assertTrue(dependency.include)

    def test_corpus_environment_variables(self):
        env_vars = {d.name: d.env_var for d in FIXED_DEPENDENCIES}
        self.assertEqual(env_vars['toml-test'], 'BQ_TOML_TEST_ROOT')
        self.assertEqual(env_vars['UnrealEngine'], 'BQ_UNREAL_ENGINE_ROOT')

    def test_bson_corpus_keeps_only_its_sub_path_of_the_specifications_archive(self):
        bson = next(d for d in deps.MANIFEST if d.name == 'bson-corpus')
        self.assertIn('source/bson-corpus/**', bson.include)
        self.assertTrue(fetch.selected(PurePosixPath('source/bson-corpus/tests/array.json'),
                                       bson.include))
        self.assertFalse(fetch.selected(PurePosixPath('source/crud/tests/x.json'), bson.include))

    def test_xmlts_keeps_its_xmlconf_folder(self):
        xmlts = next(d for d in deps.MANIFEST if d.name == 'xmlts')
        self.assertFalse(xmlts.strip_top)
        self.assertEqual(xmlts.probe, 'xmlconf/xmlconf.xml')

def release(tag, *assets, base='https://example.invalid'):
    return {'tag_name': tag,
            'assets': [{'name': name, 'browser_download_url': f'{base}/{tag}/{name}'}
                       for name in assets]}


class ReleaseFixture(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.dep = self.root / 'dep'
        self.lock = self.root / 'deps.lock'
        self.boost = next(d for d in deps.MANIFEST if d.name == 'boost')
        self.corpus = deps.Dependency(name='corpus', group=deps.TESTS, probe='c.txt',
                                      env_var='BQ_CORPUS_ROOT', file_name='c.txt')
        self.manifest = (self.boost, self.corpus)
        self.lock_entries = {
            'boost': {'version': '1.91.0', 'url': 'https://example.invalid/boost-1.91.0.tar.xz',
                      'sha256': '1' * 64},
            'corpus': {'version': 'abc', 'url': 'https://example.invalid/abc.tar.gz',
                       'sha256': '2' * 64},
        }
        self.lock.write_text(json.dumps(self.lock_entries), encoding='utf-8')
        self.releases = {'boostorg/boost': [
            release('boost-1.93.0.beta1', 'boost-1.93.0.beta1-b2-nodocs.tar.xz'),
            release('boost-1.92.0', 'boost-1.92.0-b2-nodocs.tar.xz',
                    'boost-1.92.0-b2-nodocs.tar.xz.txt', 'boost-1.92.0-b2-nodocs.zip'),
            release('boost-1.91.0-1', 'boost-1.91.0-1-b2-nodocs.tar.xz'),
            release('boost-1.91.0', 'boost-1.91.0-b2-nodocs.tar.xz'),
        ]}
        self.requested = []

    def list_releases(self, repository):
        self.requested.append(repository)
        return self.releases[repository]

    def run_fetch(self, *arguments):
        output = io.StringIO()
        with contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
            code = fetch.main(['--dep-dir', str(self.dep), '--lock', str(self.lock), *arguments],
                              manifest=self.manifest, list_releases=self.list_releases)
        return code, output.getvalue()


class ReleaseTest(ReleaseFixture):
    def test_check_lists_the_newest_stable_release_and_ignores_betas(self):
        code, output = self.run_fetch('--check')

        self.assertEqual(code, 0)
        self.assertIn('boost: 1.92.0 (lock 1.91.0)', output)
        self.assertNotIn('beta', output)
        self.assertEqual(self.requested, ['boostorg/boost'])
        self.assertFalse(self.dep.exists())

    def test_check_accepts_a_respin(self):
        self.releases['boostorg/boost'] = self.releases['boostorg/boost'][2:]

        _, output = self.run_fetch('--check')

        self.assertIn('boost: 1.91.0-1 (lock 1.91.0)', output)

    def test_check_says_when_the_lock_is_current(self):
        self.lock_entries['boost']['version'] = '1.92.0'
        self.lock.write_text(json.dumps(self.lock_entries), encoding='utf-8')

        code, output = self.run_fetch('--check')

        self.assertEqual(code, 0)
        self.assertNotIn('boost:', output)

    def test_update_moves_library_entries_to_the_newest_release_and_installs_nothing(self):
        upstream = self.root / 'upstream'
        (upstream / 'boost-1.92.0').mkdir(parents=True)
        archive = upstream / 'boost-1.92.0/boost-1.92.0-b2-nodocs.tar.xz'
        with tarfile.open(archive, 'w:xz') as tar:
            info = tarfile.TarInfo('boost-1.92.0/boost/version.hpp')
            info.size = 3
            tar.addfile(info, io.BytesIO(b'192'))
        self.releases['boostorg/boost'] = [
            release('boost-1.92.0', 'boost-1.92.0-b2-nodocs.tar.xz', base=upstream.as_uri())]

        code, output = self.run_fetch('--update')

        self.assertEqual(code, 0, output)
        lock = json.loads(self.lock.read_text(encoding='utf-8'))
        self.assertEqual(lock['boost'], {
            'version': '1.92.0', 'url': archive.as_uri(),
            'sha256': hashlib.sha256(archive.read_bytes()).hexdigest()})
        self.assertEqual(lock['corpus'], self.lock_entries['corpus'])
        self.assertTrue((self.dep / '.cache').is_dir())
        self.assertFalse((self.dep / 'boost').exists())
        self.assertIn('boost: 1.91.0 -> 1.92.0', output)

    def test_update_with_a_current_lock_leaves_the_lock_file_alone(self):
        self.lock_entries['boost']['version'] = '1.92.0'
        text = json.dumps(self.lock_entries)
        self.lock.write_text(text, encoding='utf-8')
        (self.dep / 'boost').mkdir(parents=True)

        code, _ = self.run_fetch('--update')

        self.assertEqual(code, 0)
        self.assertEqual(self.lock.read_text(encoding='utf-8'), text)


class DailyCheckTest(ReleaseFixture):
    DAY = 24 * 60 * 60

    def daily_check(self, now, list_releases=None):
        return fetch.daily_check(self.manifest, self.lock, self.dep / '.cache',
                                 list_releases or self.list_releases, now=now)

    def test_note_names_newer_releases_and_the_update_command(self):
        note = self.daily_check(now=1000.0)

        self.assertIn('boost 1.92.0 (lock 1.91.0)', note)
        self.assertIn('python build/fetch.py --update', note)

    def test_runs_at_most_once_a_day(self):
        self.daily_check(now=1000.0)

        self.assertIsNone(self.daily_check(now=1000.0 + self.DAY - 1))
        self.assertEqual(len(self.requested), 1)
        self.assertIsNotNone(self.daily_check(now=1000.0 + self.DAY))
        self.assertEqual(len(self.requested), 2)

    def test_offline_prints_nothing_and_waits_a_day(self):
        def offline(repository):
            self.requested.append(repository)
            raise OSError('network is unreachable')

        self.assertIsNone(self.daily_check(now=1000.0, list_releases=offline))
        self.assertIsNone(self.daily_check(now=2000.0))
        self.assertEqual(len(self.requested), 1)

    def test_no_note_when_the_lock_is_current(self):
        self.lock_entries['boost']['version'] = '1.92.0'
        self.lock.write_text(json.dumps(self.lock_entries), encoding='utf-8')

        self.assertIsNone(self.daily_check(now=1000.0))


class TerminalStream(io.StringIO):
    def isatty(self):
        return True


class ProgressLineTest(unittest.TestCase):
    def test_shows_received_size_and_percentage_on_a_terminal(self):
        stream = TerminalStream()
        progress = fetch.ProgressLine(stream)

        progress.show(2_500_000, 10_000_000)
        progress.close()

        self.assertIn('2.5 MB of 10.0 MB (25%)', stream.getvalue())
        self.assertTrue(stream.getvalue().startswith('\r'))
        self.assertTrue(stream.getvalue().endswith('\n'))

    def test_is_silent_when_the_stream_is_not_a_terminal(self):
        stream = io.StringIO()
        progress = fetch.ProgressLine(stream)

        progress.show(2_500_000, 10_000_000)
        progress.close()

        self.assertEqual(stream.getvalue(), '')


if __name__ == '__main__':
    unittest.main()
