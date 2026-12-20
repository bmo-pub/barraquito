"""Smoke test of the benchmark program: a copy with a small data/ folder next to it, tiny timing.

Usage: python build/benchmark_smoke.py BENCHMARK BQT  (scons alias `benchmark_smoke`)
"""

import glob
import os
import re
import stat
import shutil
import subprocess
import sys
import tempfile
import unittest

TINY_TIMING = ['--rounds=1', '--min-time=0.02', '--warmup=0']
EXTENSIONS = {'bqd': 'bqd', 'bqz': 'bqz', 'msgpack': 'msgpack', 'cbor': 'cbor', 'bson': 'bson',
              'json': 'json', 'xml': 'xml', 'json+lz4': 'json.lz4', 'msgpack+lz4': 'msgpack.lz4'}
# The third-party libraries: their load rows and save rows by format.
BASELINES = {
    'boost.json': ({'json', 'json+lz4'}, {'json', 'json+lz4'}),
    'boost.json-arena': ({'json', 'json+lz4'}, set()),
    'rapidjson': ({'json', 'json+lz4'}, {'json', 'json+lz4'}),
    'nlohmann': ({'json', 'json+lz4'}, {'json', 'json+lz4'}),
    'msgpack-cxx': ({'msgpack', 'msgpack+lz4'}, {'msgpack', 'msgpack+lz4'}),
    'pugixml': ({'xml'}, {'xml'}),
}


class BenchmarkSmokeTest(unittest.TestCase):
    benchmark = None
    bqt = None

    def setUp(self):
        self.place = tempfile.mkdtemp(prefix='bq_benchmark_smoke_')
        self.addCleanup(shutil.rmtree, self.place, ignore_errors=True)
        program_dir = os.path.join(self.place, 'bin')
        self.data = os.path.join(program_dir, 'data')
        os.makedirs(os.path.join(self.data, 'third-party'))
        self.program = os.path.join(program_dir, os.path.basename(self.benchmark))
        shutil.copy2(self.benchmark, self.program)
        self.make_bqd('tiny.bqd', '{"net": {"host": "a", "port": "80"}, "name": "tiny"}')
        self.make_bqd(os.path.join('third-party', 'nested.bqd'), '{"a": {"b": "c"}}')
        self.write(os.path.join('third-party', 'only.json'), '{"x": "1"}')
        self.write('README.md', 'input rule')
        self.write(os.path.join('third-party', 'LICENSE_1_0.txt'), 'license')
        self.write('notes.txt', 'unknown')
        self.work = os.path.join(self.place, 'work')
        os.makedirs(self.work)

    def write(self, name, text):
        with open(os.path.join(self.data, name), 'w', encoding='utf-8') as file:
            file.write(text)

    def make_bqd(self, name, json_text):
        source = os.path.join(self.place, 'source.json')
        with open(source, 'w', encoding='utf-8') as file:
            file.write(json_text)
        subprocess.run([self.bqt, source, '-o', os.path.join(self.data, name)], check=True)

    def run_program(self, *arguments):
        return subprocess.run([self.program, *arguments], cwd=self.work, capture_output=True,
                              text=True, timeout=120)

    def run_to_stdout(self, *arguments):
        run = self.run_program(*TINY_TIMING, '--out=-', *arguments)
        self.assertEqual(run.returncode, 0, run.stderr)
        return run.stdout

    def data_files(self):
        found = {}
        for folder, _, names in os.walk(self.data):
            for name in names:
                path = os.path.join(folder, name)
                found[os.path.relpath(path, self.data).replace(os.sep, '/')] = (
                    os.stat(path).st_mtime_ns)
        return found

    @staticmethod
    def built_formats(result):
        line = re.search(r'^# formats: (.*)$', result, re.MULTILINE).group(1)
        return line.split(', ')

    @staticmethod
    def files_made(result):
        return int(re.search(r'^# conversion: (\d+) files made in [0-9.]+ s$', result,
                             re.MULTILINE).group(1))

    @staticmethod
    def libraries(result):
        line = re.search(r'^# libraries: (.*)$', result, re.MULTILINE).group(1)
        return {item.split(' ')[0] for item in line.split(', ')}

    @staticmethod
    def missing_libraries(result):
        found = re.search(r'^# note: libraries not in this build, no rows: (.*)$', result,
                          re.MULTILINE)
        return {item.split(' ')[0] for item in found.group(1).split(', ')} if found else set()

    @staticmethod
    def measured_rows(result):
        rows = [line.split() for line in result.splitlines() if not line.startswith('#')]
        return {(row[0], row[1], row[2]) for row in rows
                if len(row) > 3 and row[:3] != ['input', 'op', 'row']}

    def test_without_data_option_it_measures_the_data_folder_next_to_it(self):
        run = self.run_program(*TINY_TIMING)

        self.assertEqual(run.returncode, 0, run.stderr)
        results = glob.glob(os.path.join(self.work, 'result-*.txt'))
        self.assertEqual(len(results), 1, os.listdir(self.work))
        with open(results[0], encoding='utf-8') as file:
            result = file.read()
        self.assertIn('# timing: 1 rounds of at least 0.02 s per row, 0.00 s warm-up', result)
        self.assertIn('# cpu: ', result)
        self.assertIn('# libraries: ', result)
        self.assertIn(f'# data: {self.data}', result)
        self.assertIn('# input data/tiny: source data/tiny.bqd', result)
        self.assertIn('# input data/third-party/nested: source data/third-party/nested.bqd', result)
        self.assertIn('# note: ignored files: data/notes.txt\n', result)
        self.assertIn('# input data/third-party/only: source data/third-party/only.json', result)
        measured = self.measured_rows(result)
        for stem in ('data/tiny', 'data/third-party/nested', 'data/third-party/only'):
            self.assertIn((stem, 'load', 'bqd:bq-arena'), measured)
            self.assertIn((stem, 'load', 'bqd:bq'), measured)
            self.assertIn((stem, 'save', 'bqd:bq'), measured)
        self.assertNotIn('failed', result)
        self.assertIn('[1/3] data/third-party/nested', run.stderr)

    def test_the_first_run_makes_every_format_and_measures_it(self):
        result = self.run_to_stdout()

        formats = self.built_formats(result)
        self.assertIn('bqd', formats)
        files = self.data_files()
        for stem in ('tiny', 'third-party/nested', 'third-party/only'):
            for name in formats:
                self.assertIn(f'{stem}.{EXTENSIONS[name]}', files)
        self.assertEqual(self.files_made(result), 3 * (len(formats) - 1))
        measured = {(stem, op, row.split(':')[0]) for stem, op, row in self.measured_rows(result)}
        for stem in ('data/tiny', 'data/third-party/nested', 'data/third-party/only'):
            for name in formats:
                self.assertIn((stem, 'load', name), measured)
                self.assertIn((stem, 'save', name), measured)
        self.assertNotIn('failed', result)
        missing = [name for name in EXTENSIONS if name not in formats]
        if missing:
            self.assertIn(f'# note: formats not in this build, no rows and no files: '
                          f'{", ".join(missing)}\n', result)
        else:
            self.assertNotIn('formats not in this build', result)
            with open(os.path.join(self.data, 'tiny.json.lz4'), 'rb') as file:
                self.assertEqual(file.read(4), bytes.fromhex('04224d18'))

    def test_the_second_run_makes_nothing(self):
        self.run_to_stdout()
        before = self.data_files()

        result = self.run_to_stdout()

        self.assertEqual(self.files_made(result), 0)
        self.assertEqual(self.data_files(), before)

    def test_a_folder_of_json_files_has_json_as_the_source(self):
        shutil.rmtree(self.data)
        os.makedirs(self.data)
        self.write('events.json', '[{"id": "1", "tags": ["a", "b"]}, {"id": "2"}]')
        self.write('numbers.json', '[1.5, 2, -3e10, 4]')

        result = self.run_to_stdout()

        self.assertIn('# input data/events: source data/events.json', result)
        self.assertIn('# input data/numbers: source data/numbers.json', result)
        self.assertEqual(self.files_made(result), 2 * (len(self.built_formats(result)) - 1))
        self.assertIn('numbers.bqd', self.data_files())
        self.assertNotIn('failed', result)

    def test_every_baseline_has_rows_on_its_formats_or_is_named_as_missing(self):
        self.write('events.json', '[{"id": "1", "tags": ["a", "b"]}, {"id": "2"}]')

        result = self.run_to_stdout()

        formats = set(self.built_formats(result))
        present = self.libraries(result)
        missing = self.missing_libraries(result)
        self.assertIn('barraquito', present)
        if 'json' in formats:
            self.assertIn('boost.json', present)
        self.assertEqual(missing & present, set())
        measured = self.measured_rows(result)
        for library, (loads, saves) in BASELINES.items():
            versioned = library.removesuffix('-arena')
            self.assertIn(versioned, present | missing)
            for op, row_formats in (('load', loads), ('save', saves)):
                for name in row_formats:
                    expected = versioned in present and name in formats
                    for stem in ('data/tiny', 'data/events'):
                        self.assertEqual((stem, op, f'{name}:{library}') in measured, expected,
                                         (stem, op, name, library))
        self.assertNotIn('failed', result)

    def test_a_data_folder_that_is_not_writable_stops_the_run(self):
        mode = stat.S_IRUSR | stat.S_IXUSR
        os.chmod(self.data, mode)
        self.addCleanup(os.chmod, self.data, stat.S_IRWXU)

        run = self.run_program(*TINY_TIMING, '--out=-')

        self.assertNotEqual(run.returncode, 0)
        self.assertIn('not writable', run.stderr)
        self.assertIn(self.data, run.stderr)
        self.assertNotIn('load', run.stdout)

    def test_quick_with_data_option_writes_to_standard_output(self):
        run = self.run_program('--quick', *TINY_TIMING, f'--data={self.data}', '--out=-')

        self.assertEqual(run.returncode, 0, run.stderr)
        self.assertIn('# timing: 1 rounds of at least 0.02 s per row, 0.00 s warm-up (--quick)',
                      run.stdout)
        self.assertEqual(glob.glob(os.path.join(self.work, 'result-*.txt')), [])

    def test_several_data_options_measure_every_folder_and_name_stems_by_their_root(self):
        other = os.path.join(self.place, 'more-data')
        os.makedirs(other)
        with open(os.path.join(other, 'extra.json'), 'w', encoding='utf-8') as file:
            file.write('{"y": "2"}')

        result = self.run_to_stdout(f'--data={self.data}', f'--data={other}', '--formats=bqd')

        self.assertIn(f'# data: {self.data}, {other}\n', result)
        self.assertIn('# input more-data/extra: source more-data/extra.json', result)
        self.assertIn('# input data/tiny: source data/tiny.bqd', result)
        self.assertIn('extra.bqd', os.listdir(other))
        self.assertEqual({stem for stem, _, _ in self.measured_rows(result)},
                         {'data/tiny', 'data/third-party/nested', 'data/third-party/only',
                          'more-data/extra'})
        self.assertNotIn('failed', result)

    def test_a_missing_data_folder_stops_with_a_message(self):
        run = self.run_program(*TINY_TIMING, '--data=' + os.path.join(self.place, 'none'))

        self.assertNotEqual(run.returncode, 0)
        self.assertIn('data folder', run.stderr)

    def test_filters_keep_only_the_matching_rows_and_the_reference_rows(self):
        result = self.run_to_stdout('--inputs=data/tiny', '--formats=bqd,bqz')

        measured = self.measured_rows(result)
        self.assertEqual({stem for stem, _, _ in measured}, {'data/tiny'})
        allowed = {'bqd'} | ({'bqz'} if 'bqz' in self.built_formats(result) else set())
        self.assertEqual({row.split(':')[0] for _, _, row in measured}, allowed)
        self.assertIn(('data/tiny', 'load', 'bqd:bq-arena'), measured)
        self.assertIn(('data/tiny', 'save', 'bqd:bq'), measured)
        self.assertNotIn('failed', result)

    def test_reference_rows_run_also_when_filtered_out(self):
        result = self.run_to_stdout('--inputs=data/tiny', '--formats=bqd', '--libraries=bq-view')

        self.assertEqual({(op, row) for _, op, row in self.measured_rows(result)},
                         {('load', 'bqd:bq-arena'), ('load', 'bqd:bq-view'), ('save', 'bqd:bq')})

    def test_a_library_glob_also_selects_the_rows_with_a_thread_suffix(self):
        result = self.run_to_stdout('--inputs=data/tiny', '--formats=bqz', '--libraries=bq',
                                    '--threads=2')
        if 'bqz' not in self.built_formats(result):
            self.skipTest('bqz is not built')

        rows = {(op, row) for _, op, row in self.measured_rows(result)}
        self.assertTrue({('load', 'bqz:bq/1'), ('load', 'bqz:bq/2'), ('save', 'bqz:bq/1'),
                         ('save', 'bqz:bq/2')} <= rows, rows)
        self.assertNotIn(('load', 'bqz:bq-view/1'), rows)

    def test_inputs_also_limit_the_conversion(self):
        result = self.run_to_stdout('--inputs=data/third-party/n*')

        files = self.data_files()
        self.assertEqual(self.files_made(result), len(self.built_formats(result)) - 1)
        self.assertIn('third-party/nested.json', files)
        self.assertNotIn('tiny.json', files)
        self.assertNotIn('third-party/only.bqd', files)
        self.assertEqual({stem for stem, _, _ in self.measured_rows(result)},
                         {'data/third-party/nested'})

    def test_a_filter_that_matches_nothing_stops_with_a_message_that_names_it(self):
        for option in ('--inputs=tinny', '--formats=bqd,jsn', '--libraries=rapidjsn'):
            with self.subTest(option=option):
                run = self.run_program(*TINY_TIMING, '--out=-', option)

                self.assertNotEqual(run.returncode, 0)
                name, glob = option.split('=')
                self.assertIn(name, run.stderr)
                self.assertIn(glob.split(',')[-1], run.stderr)
                self.assertNotIn('load', run.stdout)
        self.assertNotIn('tiny.json', self.data_files())

    def test_no_load_and_no_save_leave_out_their_groups(self):
        for option, kept in (('--no-load', 'save'), ('--no-save', 'load')):
            with self.subTest(option=option):
                result = self.run_to_stdout('--inputs=data/tiny', '--formats=bqd', option)

                self.assertEqual({op for _, op, _ in self.measured_rows(result)}, {kept})

    def test_diagnostics_add_the_arena_reuse_rows(self):
        plain = self.run_to_stdout('--inputs=data/tiny', '--formats=bqd,msgpack')
        self.assertNotIn('bq-arena-reuse', plain)

        result = self.run_to_stdout('--inputs=data/tiny', '--formats=bqd,msgpack', '--diagnostics')

        measured = self.measured_rows(result)
        self.assertIn(('data/tiny', 'load', 'bqd:bq-arena-reuse'), measured)
        if 'msgpack' in self.built_formats(result):
            self.assertIn(('data/tiny', 'load', 'msgpack:bq-arena-reuse'), measured)
        self.assertIn('# diagnostics: ', result)
        self.assertNotIn('failed', result)

    def test_cpu_pins_the_measuring_thread(self):
        result = self.run_to_stdout('--inputs=data/tiny', '--formats=bqd', '--cpu=0')

        self.assertIn('# pinned cpu: 0\n', result)

    def test_an_unknown_option_stops_with_the_usage(self):
        run = self.run_program('--fast')

        self.assertNotEqual(run.returncode, 0)
        self.assertIn('--fast', run.stderr)
        self.assertIn('usage: benchmark', run.stderr)


if __name__ == '__main__':
    BenchmarkSmokeTest.benchmark, BenchmarkSmokeTest.bqt = sys.argv[1:3]
    unittest.main(argv=sys.argv[:1])
