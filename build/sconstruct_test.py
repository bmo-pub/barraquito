"""Runs build/SConstruct with SCons in a scratch project. No test uses the network: a
sitecustomize stub replaces urllib.request.urlopen, logs each URL and serves a local file."""
import json
import os
import shutil
import subprocess
import tempfile
import textwrap
import unittest
from pathlib import Path

BUILD = Path(__file__).resolve().parent
PROJECT = BUILD.parent


def tinydep_script():
    """The tinydep.py that the lookup tests use: $TINYDEP_SCRIPT, else build/tinydep.py."""
    script = os.environ.get('TINYDEP_SCRIPT')
    return Path(script) if script else BUILD / 'tinydep.py'


TINYDEP = tinydep_script()
MANIFESTS = ('tinydep.toml', 'tests.toml', 'benchmark.toml', 'benchmark-data.toml', 'manual.toml')

URLOPEN_STUB = '''
import io, os, urllib.request

def urlopen(url, *args, **kwargs):
    with open(os.environ['STUB_URL_LOG'], 'a') as log:
        log.write(str(url) + '\\n')
    served = os.environ.get('STUB_URL_FILE')
    if not served:
        raise urllib.error.URLError('network disabled in tests')
    with open(served, 'rb') as file:
        return io.BytesIO(file.read())

urllib.request.urlopen = urlopen
'''

RECORDING_TINYDEP = '''
import json, os, sys
from pathlib import Path
with open(Path(__file__).parent / 'tinydep-calls.json', 'a') as log:
    log.write(json.dumps(sys.argv[1:]) + '\\n')
sys.exit(int(os.environ.get('FAKE_TINYDEP_STATUS', '0')))
'''


class SConstructTestCase(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp(prefix='bq-sconstruct-'))
        self.addCleanup(shutil.rmtree, self.root)
        self.build = self.root / 'project' / 'build'
        self.build.mkdir(parents=True)
        for name in ('SConstruct', 'symbol_guard.py'):
            shutil.copy(BUILD / name, self.build)
        for name in MANIFESTS:
            shutil.copy(BUILD / name, self.build)
        (self.root / 'project' / 'src').symlink_to(PROJECT / 'src')
        stub = self.root / 'stub'
        stub.mkdir()
        (stub / 'sitecustomize.py').write_text(URLOPEN_STUB)
        self.url_log = self.root / 'urls.log'
        self.environ = {key: value for key, value in os.environ.items()
                        if not key.startswith('BQ_')}
        self.environ.update(PYTHONPATH=str(stub), STUB_URL_LOG=str(self.url_log))

    def scons(self, *arguments):
        result = subprocess.run(['scons', '-Q', *arguments], cwd=self.build, env=self.environ,
                                capture_output=True, text=True)
        self.output = result.stdout + result.stderr
        return result.returncode

    def assert_scons_ok(self, *arguments):
        self.assertEqual(self.scons(*arguments), 0, self.output)

    def assert_scons_fails(self, *arguments):
        self.assertNotEqual(self.scons(*arguments), 0, self.output)

    def tinydep_calls(self):
        log = self.build / 'tinydep-calls.json'
        return [json.loads(line) for line in log.read_text().splitlines()] if log.exists() else []

    def urls(self):
        return self.url_log.read_text().splitlines() if self.url_log.exists() else []


class MissingTinydepTest(SConstructTestCase):
    def test_build_without_tinydep_asks_for_fetch_and_uses_no_network(self):
        self.assert_scons_fails()
        self.assertIn('run `scons fetch`', self.output)
        self.assertEqual(self.urls(), [])
        self.assertFalse((self.build / 'tinydep.py').exists())

    def test_fetch_downloads_the_latest_tinydep_and_runs_it(self):
        served = self.root / 'served-tinydep.py'
        served.write_text(RECORDING_TINYDEP)
        self.environ['STUB_URL_FILE'] = str(served)
        self.assert_scons_ok('fetch')
        self.assertEqual(
            self.urls(), ['https://github.com/bmo-pub/tinydep/releases/latest/download/tinydep.py'])
        self.assertEqual((self.build / 'tinydep.py').read_text(), RECORDING_TINYDEP)
        self.assertEqual(len(self.tinydep_calls()), 1)

    def test_failed_download_stops_fetch_and_leaves_no_script(self):
        self.assert_scons_fails('fetch')
        self.assertIn('network disabled in tests', self.output)
        self.assertEqual(list(self.build.glob('tinydep.py*')), [])


class FetchOptionsTest(SConstructTestCase):
    def setUp(self):
        super().setUp()
        (self.build / 'tinydep.py').write_text(RECORDING_TINYDEP)

    def fetch_arguments(self, *options):
        self.assert_scons_ok('fetch', *options)
        [arguments] = self.tinydep_calls()
        (self.build / 'tinydep-calls.json').unlink()
        self.assertEqual(arguments[:2], ['-C', str(self.build)])
        return [Path(argument).name if argument.endswith('.toml') else argument
                for argument in arguments[2:]]

    def test_present_tinydep_is_kept(self):
        self.fetch_arguments()
        self.assertEqual(self.urls(), [])
        self.assertEqual((self.build / 'tinydep.py').read_text(), RECORDING_TINYDEP)

    def test_options_choose_manifests(self):
        self.assertEqual(self.fetch_arguments(), ['tinydep.toml'])
        self.assertEqual(self.fetch_arguments('--tests'), ['tinydep.toml', 'tests.toml'])
        self.assertEqual(self.fetch_arguments('--benchmark'),
                         ['tinydep.toml', 'benchmark.toml', 'benchmark-data.toml'])
        self.assertEqual(self.fetch_arguments('--all', '--force'),
                         ['tinydep.toml', 'tests.toml', 'benchmark.toml', 'benchmark-data.toml',
                          '--force'])

    def test_manifests_are_build_files_given_by_absolute_path(self):
        self.assert_scons_ok('fetch', '--tests')
        [arguments] = self.tinydep_calls()
        self.assertEqual(arguments, ['-C', str(self.build), str(self.build / 'tinydep.toml'),
                                     str(self.build / 'tests.toml')])

    def test_tinydep_failure_is_the_fetch_status(self):
        self.environ['FAKE_TINYDEP_STATUS'] = '1'
        self.assertEqual(self.scons('fetch'), 1, self.output)


@unittest.skipUnless(TINYDEP.is_file(),
                     f'no tinydep script at {TINYDEP}; run `scons fetch` or set TINYDEP_SCRIPT')
class LookupTest(SConstructTestCase):
    def setUp(self):
        super().setUp()
        shutil.copy(TINYDEP, self.build / 'tinydep.py')
        self.boost = self.make_package('override-boost', 'boost/version.hpp')
        (self.boost / 'libs/program_options/src').mkdir(parents=True)
        self.environ['BQ_BOOST_ROOT'] = str(self.boost)

    def make_package(self, where, probe, marker=None):
        folder = self.root / where
        (folder / probe).parent.mkdir(parents=True, exist_ok=True)
        (folder / probe).write_text('')
        if marker is not None:
            (folder / '.tinydep').write_text(marker + '\n')
        return folder

    def dry_run(self, *arguments):
        return self.scons('-n', *arguments)

    def test_missing_boost_stops_the_build(self):
        del self.environ['BQ_BOOST_ROOT']
        self.assertNotEqual(self.dry_run(), 0, self.output)
        self.assertIn('barraquito: error: boost: not found; provide '
                      f'{self.build / "dep" / "boost"} with boost/version.hpp or set BQ_BOOST_ROOT',
                      self.output)
        self.assertIn('`scons fetch`', self.output)

    def test_override_without_probe_is_an_error(self):
        self.environ['BQ_BOOST_ROOT'] = str(self.root / 'empty')
        self.assertNotEqual(self.dry_run(), 0, self.output)
        self.assertIn('barraquito: error: boost: BQ_BOOST_ROOT=', self.output)
        self.assertIn('does not contain boost/version.hpp', self.output)
        self.assertNotIn('g++', self.output)

    def test_found_packages_print_label_path_and_managed_mark(self):
        self.make_package('project/build/dep/rapidjson', 'include/rapidjson/document.h',
                          marker='old recipe')
        self.make_package('project/build/dep/csv-spectrum', 'csvs/comma_in_quotes.csv')
        self.assert_scons_ok('-n')
        self.assertIn(f'barraquito: boost ({self.boost})\n', self.output)
        self.assertIn('barraquito: corpus csv-spectrum '
                      f'({self.build / "dep" / "csv-spectrum"})\n', self.output)
        self.assertIn('barraquito: benchmark baseline rapidjson '
                      f'({self.build / "dep" / "rapidjson" / "include"}) [managed]\n',
                      self.output)
        self.assertLess(self.output.index('corpus csv-spectrum'),
                        self.output.index('benchmark baseline rapidjson'))

    def test_stale_package_prints_a_note_and_is_used(self):
        self.make_package('project/build/dep/csv-spectrum', 'csvs/comma_in_quotes.csv',
                          marker='old recipe')
        self.assert_scons_ok('-n')
        self.assertIn('barraquito: note: csv-spectrum: out of date, run `scons fetch --tests`',
                      self.output)
        self.assertRegex(self.output, r'barraquito: corpus csv-spectrum \(.*\) \[managed\]\n')

    def test_missing_packages_print_how_to_get_them(self):
        self.assert_scons_ok('-n')
        dep = self.build / 'dep'
        self.assertIn(f'barraquito: note: csv-spectrum: not found; provide {dep / "csv-spectrum"} '
                      'with csvs/comma_in_quotes.csv or set BQ_CSV_SPECTRUM_ROOT; get it with '
                      '`scons fetch --tests`; skipping the csv-spectrum corpus test', self.output)
        self.assertIn(f'rapidjson: not found; provide {dep / "rapidjson"} with '
                      'include/rapidjson/document.h or set BQ_RAPIDJSON_ROOT; get it with '
                      '`scons fetch --benchmark`', self.output)
        self.assertIn(f'UnrealEngine: not found; provide {dep / "UnrealEngine"} with '
                      'Engine/Config/BaseEngine.ini or set BQ_UNREAL_ENGINE_ROOT; copy the '
                      'Engine/Config folder', self.output)

    def test_manifest_package_without_use_entry_stops_the_build(self):
        with open(self.build / 'tests.toml', 'a') as manifest:
            manifest.write('\n[extra]\nprobe = "x"\n')
        self.assertNotEqual(self.dry_run(), 0, self.output)
        self.assertIn('barraquito: error: extra: no entry in DEPENDENCY_USES', self.output)
        self.assertNotIn('g++', self.output)

    def test_use_entry_without_package_stops_the_build(self):
        manifest = self.build / 'manual.toml'
        manifest.write_text(manifest.read_text().replace('[UnrealEngine]', '[Unreal]'))
        self.assertNotEqual(self.dry_run(), 0, self.output)
        self.assertIn('barraquito: error: UnrealEngine: in DEPENDENCY_USES but in no', self.output)
        self.assertIn('barraquito: error: Unreal: no entry in DEPENDENCY_USES', self.output)
        self.assertNotIn('g++', self.output)

    def test_manual_package_without_manual_text_stops_the_build(self):
        with open(self.build / 'manual.toml', 'a') as manifest:
            manifest.write('\n[extra]\nprobe = "x"\n')
        self.assertNotEqual(self.dry_run(), 0, self.output)
        self.assertIn('barraquito: error: extra: no entry in DEPENDENCY_USES', self.output)
        self.assertIn('barraquito: error: extra: no manual text for manual.toml in '
                      'build/SConstruct', self.output)

    def test_help_lists_the_fetch_options(self):
        self.assert_scons_ok('-h')
        self.assertIn('scons fetch options:\n'
                      '  --tests      also fetch the test corpora\n'
                      '  --benchmark  also fetch the benchmark baselines and benchmark data\n'
                      '  --all        fetch every package that can be fetched\n'
                      '  --force      also replace build/dep folders without a .tinydep marker '
                      '(your own copies)\n', self.output)

    def test_boost_and_boost_json_data_need_the_same_fetch_text(self):
        manifest = self.build / 'tinydep.toml'
        manifest.write_text(manifest.read_text().replace('boost-1.92.0-b2-nodocs.tar.xz"',
                                                         'boost-1.92.0-b2-nodocs.tar.gz"'))
        self.assertNotEqual(self.dry_run(), 0, self.output)
        self.assertIn('barraquito: error: boost and boost-json-data need the same `fetch` text',
                      self.output)
        self.assertNotIn('g++', self.output)

    def test_boost_json_data_feeds_the_round_trip_test_and_the_benchmark(self):
        data = self.make_package('project/build/dep/boost-json-data', 'canada.json')
        self.assert_scons_ok('-n', 'benchmark', 'test')
        self.assertIn(f'-DBQ_CORPUS_JSON_BENCH_DATA=\\"{data}\\"', self.output)
        self.assertIn(f'-DBQ_BENCHMARK_DATA=\\"{data}\\"', self.output)

    def test_the_built_in_data_folders_are_every_present_benchmark_data_package(self):
        boost_json = self.make_package('project/build/dep/boost-json-data', 'canada.json')
        samples = self.make_package('project/build/dep/benchmark-data', 'README.md')
        self.assert_scons_ok('-n', 'benchmark')
        self.assertIn(f'-DBQ_BENCHMARK_DATA=\\"{boost_json}\\",\\"{samples}\\" ', self.output)

    def test_without_benchmark_data_the_built_in_data_folder_list_is_empty(self):
        self.assert_scons_ok('-n', 'benchmark')
        self.assertIn('-DBQ_BENCHMARK_DATA= ', self.output)
        self.assertNotIn('BQ_CORPUS_JSON_BENCH_DATA', self.output)

    def test_temporary_files_go_to_intermediate_and_results_to_bin(self):
        self.assert_scons_ok('-n')
        self.assertIn('-o intermediate/gcc-debug/obj/', self.output)
        self.assertNotIn('-o gcc-debug/', self.output)
        self.assertIn(str(self.root / 'project/bin/gcc-debug/test/barraquito_test'), self.output)

    def test_extra_flags_come_after_the_build_flags(self):
        self.assert_scons_ok('-n', 'library', 'bqt', 'cxxflags=-O3 -fno-PIC', 'cflags=-DEXTRA_C',
                             'linkflags=-Wl,--as-needed')
        commands = self.output.splitlines()
        compiles = [line for line in commands if line.startswith('g++ ') and ' -c ' in line]
        links = [line for line in commands if line.startswith('g++ ') and ' -c ' not in line]
        self.assertTrue(compiles and links, self.output)
        for line in compiles:
            self.assertRegex(line, r' -O3 -fno-PIC \S+\.cpp$')
            self.assertLess(line.rfind(' -fPIC '), line.index(' -fno-PIC '))
            self.assertNotIn('EXTRA_C', line)
        for line in links:
            self.assertIn(' -Wl,--as-needed ', line)


if __name__ == '__main__':
    unittest.main()
