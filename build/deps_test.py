import tempfile
import unittest
from pathlib import Path

import deps


class LocateTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.dep = self.root / 'dep'
        self.pkg = deps.Dependency(name='pkg', group=deps.LIBRARY, probe='include/pkg.h',
                                   env_var='BQ_PKG_ROOT')

    def provide(self, folder):
        (folder / 'include').mkdir(parents=True)
        (folder / 'include/pkg.h').write_text('pkg')
        return folder

    def test_finds_the_dep_folder(self):
        self.provide(self.dep / 'pkg')

        found = deps.locate(self.pkg, self.dep, {})

        self.assertEqual(found, deps.Location(str(self.dep / 'pkg'), 'dep/pkg'))

    def test_falls_back_to_the_environment_variable(self):
        own = self.provide(self.root / 'own')

        found = deps.locate(self.pkg, self.dep, {'BQ_PKG_ROOT': str(own)})

        self.assertEqual(found, deps.Location(str(own), 'BQ_PKG_ROOT'))

    def test_dep_folder_wins_over_the_environment_variable(self):
        self.provide(self.dep / 'pkg')
        own = self.provide(self.root / 'own')

        found = deps.locate(self.pkg, self.dep, {'BQ_PKG_ROOT': str(own)})

        self.assertEqual(found.origin, 'dep/pkg')

    def test_folders_without_the_probe_file_do_not_count(self):
        (self.dep / 'pkg').mkdir(parents=True)
        (self.root / 'own').mkdir()

        self.assertIsNone(deps.locate(self.pkg, self.dep, {'BQ_PKG_ROOT': str(self.root / 'own')}))
        self.assertIsNone(deps.locate(self.pkg, self.dep, {}))


class MissingNoteTest(unittest.TestCase):
    def test_names_the_places_searched_and_the_fetch_command_with_its_group(self):
        pkg = deps.Dependency(name='pkg', group=deps.LIBRARY, probe='pkg.h', env_var='BQ_PKG_ROOT')

        self.assertEqual(deps.missing_note(pkg),
                         'pkg not found in dep/pkg or BQ_PKG_ROOT; '
                         'get it with `python build/fetch.py` (group library)')

    def test_benchmark_baselines_need_the_benchmark_option(self):
        baseline = deps.Dependency(name='base', group=deps.BENCHMARK, probe='b.h',
                                   env_var='BQ_B_ROOT')

        self.assertIn('`python build/fetch.py --benchmark` (group benchmark)',
                      deps.missing_note(baseline))

    def test_manual_dependency_says_how_to_provide_it(self):
        engine = deps.Dependency(name='engine', group=deps.TESTS, probe='e.ini',
                                 env_var='BQ_ENGINE_ROOT', manual='copy Config from a checkout')

        self.assertEqual(deps.missing_note(engine),
                         'engine not found in dep/engine or BQ_ENGINE_ROOT; '
                         'copy Config from a checkout')

if __name__ == '__main__':
    unittest.main()
