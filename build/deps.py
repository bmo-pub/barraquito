import os
from dataclasses import dataclass
from typing import NamedTuple

LIBRARY = 'library'
TESTS = 'tests'
BENCHMARK = 'benchmark'


@dataclass(frozen=True)
class Dependency:
    """One folder in dep/.

    `include` is the extract filter: paths after the archive's top folder; `dir/**` keeps a whole
    folder and `**` keeps everything. `strip_top=False` keeps the archive's top folder.
    `manual` says how to provide a dependency that cannot be fetched. `file_name` marks a
    single-file asset (not an archive), installed under that name.
    `tag_regex` and `asset` are regular expressions over GitHub release tags and asset names.
    """
    name: str
    group: str
    probe: str
    env_var: str
    include: tuple[str, ...] = ()
    strip_top: bool = True
    manual: str | None = None
    file_name: str | None = None
    repository: str | None = None
    tag_regex: str | None = None
    asset: str | None = None


MANIFEST = (
    Dependency(
        name='boost', group=LIBRARY, probe='boost/version.hpp', env_var='BQ_BOOST_ROOT',
        include=('boost/**', 'libs/program_options/src/**', 'libs/json/bench/data/**',
                 'LICENSE_1_0.txt'),
        repository='boostorg/boost', tag_regex=r'^boost-(\d+)\.(\d+)\.(\d+)(-\d+)?$',
        asset=r'^boost-[\d.]+(-\d+)?-b2-nodocs\.tar\.xz$'),
    Dependency(
        name='expat', group=LIBRARY, probe='lib/xmlparse.c', env_var='BQ_EXPAT_ROOT',
        include=('lib/**', 'COPYING'),
        repository='libexpat/libexpat', tag_regex=r'^R_(\d+)_(\d+)_(\d+)$',
        asset=r'^expat-[\d.]+\.tar\.gz$'),
    Dependency(
        name='lz4', group=LIBRARY, probe='lib/lz4.c', env_var='BQ_LZ4_ROOT',
        include=('lib/**', 'LICENSE'),
        repository='lz4/lz4', tag_regex=r'^v(\d+)\.(\d+)\.(\d+)$',
        asset=r'^lz4-[\d.]+\.tar\.gz$'),
    Dependency(
        name='rapidyaml', group=LIBRARY, probe='ryml_all.hpp', env_var='BQ_RYML_ROOT',
        file_name='ryml_all.hpp',
        repository='biojppm/rapidyaml', tag_regex=r'^v(\d+)\.(\d+)\.(\d+)$',
        asset=r'^rapidyaml\.v[\d.]+\.singlehdr\.hpp$'),
    Dependency(
        name='toml-test', group=TESTS, probe='tests/files-toml-1.1.0', env_var='BQ_TOML_TEST_ROOT',
        include=('tests/**', 'LICENSE')),
    Dependency(
        name='cbor-test-vectors', group=TESTS, probe='tests/spike/spike.cbor',
        env_var='BQ_CBOR_TEST_VECTORS_ROOT', include=('tests/**', 'LICENSE')),
    Dependency(
        name='msgpack-test-suite', group=TESTS, probe='dist/msgpack-test-suite.json',
        env_var='BQ_MSGPACK_TEST_SUITE_ROOT', include=('dist/**', 'LICENSE')),
    Dependency(
        name='JSONTestSuite', group=TESTS, probe='test_parsing/y_structure_lonely_null.json',
        env_var='BQ_JSON_TEST_SUITE_ROOT', include=('test_parsing/**', 'LICENSE')),
    Dependency(
        name='json5-tests', group=TESTS, probe='arrays/empty-array.json',
        env_var='BQ_JSON5_TESTS_ROOT', include=('**',)),
    Dependency(
        name='json_test_data', group=TESTS, probe='json_nlohmann_tests/all_unicode.json',
        env_var='BQ_JSON_TEST_DATA_ROOT', include=('**',)),
    Dependency(
        name='bson-corpus', group=TESTS, probe='source/bson-corpus/tests/array.json',
        env_var='BQ_BSON_CORPUS_ROOT', include=('source/bson-corpus/**', 'LICENSE.md')),
    Dependency(
        name='csv-spectrum', group=TESTS, probe='csvs/comma_in_quotes.csv',
        env_var='BQ_CSV_SPECTRUM_ROOT', include=('**',)),
    Dependency(
        name='yaml-test-suite', group=TESTS, probe='229Q/in.yaml',
        env_var='BQ_YAML_TEST_SUITE_ROOT', include=('**',)),
    Dependency(
        name='xmlts', group=TESTS, probe='xmlconf/xmlconf.xml', env_var='BQ_XMLTS_ROOT',
        include=('xmlconf/**',), strip_top=False),
    Dependency(
        name='UnrealEngine', group=TESTS, probe='Engine/Config/BaseEngine.ini',
        env_var='BQ_UNREAL_ENGINE_ROOT',
        manual='copy the Engine/Config folder of an Unreal Engine install or an Unreal game '
               'into dep/UnrealEngine/Engine/Config'),
    Dependency(
        name='rapidjson', group=BENCHMARK, probe='include/rapidjson/document.h',
        env_var='BQ_RAPIDJSON_ROOT', include=('include/**', 'license.txt')),
    Dependency(
        name='nlohmann_json', group=BENCHMARK, probe='single_include/nlohmann/json.hpp',
        env_var='BQ_NLOHMANN_JSON_ROOT', include=('single_include/**', 'LICENSE.MIT')),
    Dependency(
        name='msgpack', group=BENCHMARK, probe='include/msgpack.hpp', env_var='BQ_MSGPACK_ROOT',
        include=('include/**', 'LICENSE_1_0.txt')),
    Dependency(
        name='pugixml', group=BENCHMARK, probe='src/pugixml.hpp', env_var='BQ_PUGIXML_ROOT',
        include=('src/**', 'LICENSE.md')),
)


class Location(NamedTuple):
    path: str
    origin: str


def locate(dependency, dep_dir, environ):
    """Find a dependency in dep/<name>, then in the folder its environment variable names."""
    bundled = os.path.join(dep_dir, dependency.name)
    if os.path.isfile(os.path.join(bundled, dependency.probe)):
        return Location(bundled, f'dep/{dependency.name}')
    root = environ.get(dependency.env_var)
    if root and os.path.isfile(os.path.join(root, dependency.probe)):
        return Location(os.path.abspath(root), dependency.env_var)
    return None


FETCH_OPTIONS = {LIBRARY: '', TESTS: ' --tests', BENCHMARK: ' --benchmark'}


def fetch_command(dependency):
    return f'python build/fetch.py{FETCH_OPTIONS[dependency.group]}'


def missing_note(dependency):
    searched = f'{dependency.name} not found in dep/{dependency.name} or {dependency.env_var}'
    if dependency.manual:
        return f'{searched}; {dependency.manual}'
    return f'{searched}; get it with `{fetch_command(dependency)}` (group {dependency.group})'
