import os
import subprocess
import sys
import tempfile
import unittest

import compress_bench

PROJECT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
SCRIPT = os.path.join(PROJECT, 'src', 'bench', 'compress_bench.py')


class Lz4CliLookupTest(unittest.TestCase):
    def test_option_comes_before_environment(self):
        self.assertEqual(compress_bench.lz4_cli('/opt/lz4', {'BQ_LZ4_CLI': '/usr/bin/lz4'}),
                         '/opt/lz4')

    def test_environment_is_used_without_option(self):
        self.assertEqual(compress_bench.lz4_cli(None, {'BQ_LZ4_CLI': '/usr/bin/lz4'}),
                         '/usr/bin/lz4')

    def test_no_fallback_to_old_variable_dep_or_path(self):
        self.assertIsNone(compress_bench.lz4_cli(None, {'LZ4': '/usr/bin/lz4',
                                                        'PATH': os.environ.get('PATH', '')}))


BINARY = os.path.join(PROJECT, 'bin', 'gcc-release', 'bench', 'compress_bench')


@unittest.skipUnless(os.path.exists(BINARY), f'{BINARY} not built')
class WithoutLz4CliTest(unittest.TestCase):
    def run_bench(self, *extra):
        environ = {key: value for key, value in os.environ.items()
                   if key not in ('BQ_LZ4_CLI', 'LZ4')}
        with tempfile.TemporaryDirectory() as corpus:
            return subprocess.run(
                [sys.executable, SCRIPT, BINARY, f'--corpus={corpus}', '--no-samples',
                 '--shape=scene-4KiB', '--repeat=1', '--samples=1', '--seconds=0.01',
                 '--warmup=0', *extra],
                env=environ, capture_output=True, text=True, timeout=300)

    def test_bqd_and_bqz_rows_run_and_cli_rows_are_skipped(self):
        result = self.run_bench()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn('no lz4 CLI', result.stdout)
        rows = [line.split() for line in result.stdout.splitlines()
                if line.startswith('scene-4KiB')]
        self.assertEqual(len(rows), 2, result.stdout)
        bqd_row, bqz_row = rows
        self.assertEqual(bqd_row[3:9], ['-'] * 6)
        self.assertEqual(bqz_row[2], '-')
        self.assertEqual(bqz_row[-2:], ['-', '-'])

    def test_no_bqz_still_runs_bqd_rows(self):
        result = self.run_bench('--no-bqz')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(sum(line.startswith('scene-4KiB') for line in result.stdout.splitlines()),
                         1, result.stdout)


if __name__ == '__main__':
    unittest.main()
