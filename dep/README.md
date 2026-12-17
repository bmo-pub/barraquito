# Dependencies

Third-party sources for the library, the tests and the benchmarks.

## Rules

- Every dependency comes from `dep/<name>` or from the folder that its `BQ_<NAME>_ROOT` environment
  variable names, in this order. The build does not search the compiler's default paths or the
  system library path. It prints where it found each dependency.
- `dep/<name>` holds sources only. SCons builds them with Barraquito's toolchain, variant and flags.
  All outputs go to `bin/<config>/` (and objects to `build/<config>/`). `bin/<config>-shared/` and
  `build/<config>-shared/` hold the shared variant (`link=shared`).
- Boost is required. Without it, the build stops and names the fetch command. All other
  dependencies are optional. Without one, the build prints a note with the fetch command and its
  group, and skips the feature that needs it.
- A normal build does not use the network. Only `build/fetch.py` downloads.
- Do not commit fetched folders. Git tracks only this file, `dep/expat_config.h`,
  `dep/expat_rename.h`, `dep/ryml_private.hpp` and `dep/rapidyaml.cpp`.

## Fetching

`build/fetch.py` is a standalone Python 3 script (it does not need SCons). `scons fetch` runs it
and passes on its options, for example `scons fetch --all`. The script only downloads and
extracts; it never builds.

- `build/deps.py` is the manifest: one entry for each dependency, with its name, group, probe file,
  environment variable, extract filter and source. Library dependencies name a GitHub repository,
  a tag pattern and an asset pattern. Corpora and benchmark baselines name a fixed URL. SConstruct
  imports the same manifest for its lookup.
- `build/deps.lock` (committed) pins each dependency: version (or commit), URL and sha256. This is
  the published default set.

| Command | Effect |
|---|---|
| `python build/fetch.py` | Install the library dependencies exactly as the lock pins them. |
| `--tests` | Also install the test corpora. |
| `--benchmark` | Also install the benchmark baselines, and copy the Boost.JSON data from `dep/boost` into `dep/benchmark-data/boost-json/` (with `LICENSE_1_0.txt` and a `README.md`; existing files stay unchanged). |
| `--all` | Install everything. |
| `--check` | List newer library releases. Change nothing. |
| `--update` | Move each library dependency in the lock to its newest release that matches its tag pattern: download, hash and rewrite the lock. Install nothing; run `python build/fetch.py` next. Corpora and benchmark baselines never move; edit their lock entries by hand. |
| `--force` | Also replace folders that have no stamp (your own copies). |

How it works:

- Downloads go to `dep/.cache/`. The script keeps them; you can delete them at any time.
- The script checks the sha256 of each download against the lock. A mismatch stops the script: the
  archive changed upstream. The trust model is the official HTTPS URL plus the hash in the lock.
  There is no check of upstream signatures.
- The script extracts only the files that the manifest filter selects (no symlinks, no git), and
  removes the top folder of the archive.
- After an extract, the script writes the stamp `dep/<name>/.bq-dep` (the lock entry and the
  filter). Same stamp: the script skips the folder. Different stamp: it extracts again from the
  cache. No stamp: the folder is your own copy. The script leaves it and prints a note, unless you
  give `--force`.
- SCons checks for newer library releases at most once a day (timestamp in `dep/.cache/`) and
  prints a note. When the check fails (for example, offline), it prints nothing.

## Overrides

To use your own copy of a dependency, put it in `dep/<name>` (without a `.bq-dep` stamp), or set
`BQ_<NAME>_ROOT` to its folder. A folder counts only when it holds the probe file of the
manifest entry.

| Folder | Variable | Probe file | Group |
|---|---|---|---|
| `dep/boost` | `BQ_BOOST_ROOT` | `boost/version.hpp` | library (required) |
| `dep/expat` | `BQ_EXPAT_ROOT` | `lib/xmlparse.c` | library |
| `dep/lz4` | `BQ_LZ4_ROOT` | `lib/lz4.c` | library |
| `dep/rapidyaml` | `BQ_RYML_ROOT` | `ryml_all.hpp` | library |
| `dep/rapidjson` | `BQ_RAPIDJSON_ROOT` | `include/rapidjson/document.h` | benchmark |
| `dep/nlohmann_json` | `BQ_NLOHMANN_JSON_ROOT` | `single_include/nlohmann/json.hpp` | benchmark |
| `dep/msgpack` | `BQ_MSGPACK_ROOT` | `include/msgpack.hpp` | benchmark |
| `dep/pugixml` | `BQ_PUGIXML_ROOT` | `src/pugixml.hpp` | benchmark |
| `dep/<corpus>` | see [Test corpora](#test-corpora) | | tests |

## Boost

Boost is required, version 1.83 or later (a `static_assert` in `bq/detail/boost_version.hpp`). The
lock pins the release asset `boost-<version>-b2-nodocs.tar.xz` of
[boostorg/boost](https://github.com/boostorg/boost). The filter keeps `boost/**`,
`libs/program_options/src/**`, `libs/json/bench/data/**` (the 14 Boost.JSON data files) and
`LICENSE_1_0.txt` (BSL-1.0).

- The library and its tests use only header-only Boost libraries.
- SCons compiles the sources in `libs/program_options/src` into the static library
  `bin/<config>/lib/boost_program_options`. It links only into the `bqt` tool
  ([`bqt` reference](../doc/reference/bqt.md)), the test program and the `benchmark` program, never
  into the library. There is no `b2` step.
- Boost is part of the public interface: `bq::doc` holds Boost.Intrusive and Boost.Container
  types. Programs must use the Boost headers that Barraquito was built with. A mismatch fails the
  link with an undefined `bq_boost_<BOOST_VERSION>` symbol.
- MSVC builds define `BOOST_ALL_NO_LIB`, so there is no Boost auto-linking.

## rapidyaml

The YAML Format uses [rapidyaml](https://github.com/biojppm/rapidyaml) (MIT). Without it, the build
skips the YAML library and its tests. The lock pins the single-header release asset
(`rapidyaml.v<version>.singlehdr.hpp`); the script installs it as `dep/rapidyaml/ryml_all.hpp`.

rapidyaml is private to `barraquito`:

- `dep/ryml_private.hpp` renames the namespaces `c4`, `ryml` and `fast_float` to `bq_c4`,
  `bq_ryml` and `bq_fast_float`, then includes `ryml_all.hpp`. It is the only file that includes
  it. The fetched header is not changed.
- SCons compiles `dep/rapidyaml.cpp` (it defines `RYML_SINGLE_HDR_DEFINE_NOW`) and the YAML `.cpp`
  files with the rapidyaml include path, and folds the objects into `barraquito`. No public header
  includes rapidyaml, so programs do not need it, and a program can link its own rapidyaml
  (`src/test/yaml_linkage.cpp` checks this).

The build defines `RYML_USE_ASSERT=0` for rapidyaml and the files that include it. With assertions
on, 0.16.0 parses long single-line flow documents in quadratic time (issue #694). The fix (PR #695)
is not in a release yet. When a release with the fix ships, upgrade to it and remove the define.

## Expat

The XML Format reads through [Expat](https://github.com/libexpat/libexpat) (MIT,
`dep/expat/COPYING`). Without it, the build skips the XML library and the `xml_*` tests. The lock
pins the release tarball `expat-<version>.tar.gz`; the filter keeps `lib/**` and `COPYING`. The
code needs Expat 2.9.0 or later (the `*64` location API; a `static_assert` in
`bq/format/xml/expat.cpp`).

SCons compiles `lib/xmlparse.c`, `lib/xmlrole.c`, `lib/xmltok.c`, `lib/xcs.c` and one random source
(`lib/random_getrandom.c` on Linux, `lib/random_arc4random_buf.c` on macOS and BSD,
`lib/random_rand_s.c` on Windows) as C, with the config header `dep/expat_config.h` and
`XML_STATIC`. No CMake or configure step is needed.

Expat is private to `barraquito`:

- `dep/expat_rename.h` has one `#define X bq_X` for each external Expat symbol. SCons
  force-includes it when it compiles Expat and the XML `.cpp` files, and folds the objects into
  `barraquito`.
- No public header includes `expat.h`, so programs do not need it, and a program can link its own
  Expat (`src/test/xml_linkage.cpp` checks this).
- When an Expat upgrade adds a symbol, the symbol check of the library build fails and prints the
  `#define` line to add to `dep/expat_rename.h`.

## lz4

[lz4](https://github.com/lz4/lz4) (`lib/`, BSD-2-Clause) is a library dependency of bqz. Without it,
the build skips the bqz library, the `bqz_*` tests and the bqz, `json+lz4` and `msgpack+lz4`
benchmark rows; plain bqd does not
change. `formats=bqz` without lz4 is an error. The lock pins the release tarball
`lz4-<version>.tar.gz`; the filter keeps `lib/**` and `LICENSE`.

There is no separate lz4 library: `src/root/bq/format/bqz/lz4.cpp` includes `lz4.c` and
`xxhash.h` (with `XXH_INLINE_ALL`) and compiles them as C++ into `barraquito`. Every lz4 and xxHash
symbol has internal linkage, so a program can link its own lz4 too (`src/test/bqz_linkage.cpp`
checks this). `bq/format/bqz/detail/lz4.hpp` holds storage for the lz4 state; `lz4.cpp` checks its
size and alignment. Update the storage when an lz4 upgrade breaks that check.

## Benchmark baselines

The `benchmark` program compares with third-party libraries. Only the `benchmark` program sees
them, as system includes, with a `BQ_BENCHMARK_<NAME>=1` define. Without one, the program builds
without its rows, and a note line in the result file names it. Get them all with `--benchmark`.
All are header-only (pugixml in its header-only mode).

| Folder | Library | Define | Filter | License |
|---|---|---|---|---|
| `dep/rapidjson` | [RapidJSON](https://github.com/Tencent/rapidjson), pinned to a `master` commit (the last release, 1.1.0, is from 2016) | `BQ_BENCHMARK_RAPIDJSON` | `include/**`, `license.txt` | MIT |
| `dep/nlohmann_json` | [nlohmann/json](https://github.com/nlohmann/json), the single header | `BQ_BENCHMARK_NLOHMANN_JSON` | `single_include/**`, `LICENSE.MIT` | MIT |
| `dep/msgpack` | [msgpack-cxx](https://github.com/msgpack/msgpack-c) (the `cpp-*` release), built with `MSGPACK_NO_BOOST` | `BQ_BENCHMARK_MSGPACK` | `include/**`, `LICENSE_1_0.txt` | BSL-1.0 |
| `dep/pugixml` | [pugixml](https://github.com/zeux/pugixml), with `PUGIXML_HEADER_ONLY` | `BQ_BENCHMARK_PUGIXML` | `src/**`, `LICENSE.md` | MIT |

Boost.JSON (part of Boost) is the other baseline. The program finds its data in
`dep/benchmark-data/` (see [`benchmark` reference: Data folder](../doc/reference/benchmark.md#data-folder)).
`--benchmark` copies the Boost.JSON data files into `dep/benchmark-data/boost-json/`; the other
files of that folder are not fetched.

## Test corpora

Optional. Get them with `--tests`. Each Format's standing unit tests are self-contained. When a
corpus is present, the build also builds its corpus test. Without it, the build prints a note
and skips that corpus test. A full pass (with the Format spec's skip list) is required before a
Format is delivered. The lock pins each corpus to a commit archive or a release tarball with its
sha256. Archives keep the line endings of the upstream files, so `core.autocrlf` does not apply.

SCons (the `DEPENDENCY_USES` table in `build/SConstruct`) passes the absolute path of each corpus
folder it finds to the tests as a string define:

| Folder | Variable | Define | Effect |
|---|---|---|---|
| `dep/boost/libs/json/bench/data` | `BQ_BOOST_ROOT` | `BQ_CORPUS_JSON_BENCH_DATA` | round-trip test of the Boost.JSON benchmark files (`src/test/json_interop.cpp`) |
| `dep/JSONTestSuite/test_parsing` | `BQ_JSON_TEST_SUITE_ROOT` | `BQ_CORPUS_JSON_TEST_SUITE` | JSONTestSuite corpus test (`src/test/json_corpus.cpp`) |
| `dep/json5-tests` | `BQ_JSON5_TESTS_ROOT` | `BQ_CORPUS_JSON5_TESTS` | json5-tests corpus test (`src/test/json_corpus.cpp`) |
| `dep/yaml-test-suite` | `BQ_YAML_TEST_SUITE_ROOT` | `BQ_CORPUS_YAML_TEST_SUITE` | yaml-test-suite corpus test (`src/test/yaml_corpus.cpp`; needs rapidyaml) |
| `dep/toml-test` | `BQ_TOML_TEST_ROOT` | `BQ_CORPUS_TOML_TEST` | toml-test corpus test (`src/test/toml_corpus.cpp`; TOML 1.1 list) |
| `dep/cbor-test-vectors` | `BQ_CBOR_TEST_VECTORS_ROOT` | `BQ_CORPUS_CBOR_TEST_VECTORS` | cbor-test-vectors corpus test (`src/test/cbor_corpus.cpp`; Interop reader and writer) |
| `dep/msgpack-test-suite` | `BQ_MSGPACK_TEST_SUITE_ROOT` | `BQ_CORPUS_MSGPACK_TEST_SUITE` | msgpack-test-suite corpus test (`src/test/msgpack_corpus.cpp`; Native and Interop) |
| `dep/json_test_data` | `BQ_JSON_TEST_DATA_ROOT` | `BQ_CORPUS_JSON_TEST_DATA` | json_test_data corpus test (`src/test/ubjson_corpus.cpp`; UBJSON Interop and Native) and the `.bson` part of `src/test/bson_corpus.cpp` (built with `dep/bson-corpus` only) |
| `dep/bson-corpus` | `BQ_BSON_CORPUS_ROOT` | `BQ_CORPUS_BSON_CORPUS` | bson-corpus corpus test (`src/test/bson_corpus.cpp`; BSON Interop and Native) |
| `dep/csv-spectrum` | `BQ_CSV_SPECTRUM_ROOT` | `BQ_CORPUS_CSV_SPECTRUM` | csv-spectrum corpus test (`src/test/csv_corpus.cpp`; header read vs JSON twin, round trip) |
| `dep/xmlts` | `BQ_XMLTS_ROOT` | `BQ_CORPUS_XMLTS` | xmlts corpus test (`src/test/xml_corpus.cpp`; needs Expat; canonical guard, Native and Interop round trips) |
| `dep/UnrealEngine/Engine/Config` | `BQ_UNREAL_ENGINE_ROOT` (an engine root) | `BQ_CORPUS_UNREAL_ENGINE_CONFIG` | Unreal INI corpus test (`src/test/ue_ini_corpus.cpp`) |

| Folder | Source | License | Pinned | Used by |
|---|---|---|---|---|
| `dep/toml-test` | <https://github.com/toml-lang/toml-test> | MIT | `96fd088` (`main`, v2.2.0 + 19; 1.1 list: 218 valid, 502 invalid) | TOML tests (`tests/`, `tests/files-toml-1.1.0`) |
| `dep/cbor-test-vectors` | <https://github.com/cbor-wg/cbor-test-vectors> | BSD-2-Clause | `7e84843` | CBOR tests (`tests/**/*.cbor`) |
| `dep/msgpack-test-suite` | <https://github.com/kawanet/msgpack-test-suite> | MIT | `e04f6ed` | MessagePack tests (`dist/msgpack-test-suite.json`) |
| `dep/JSONTestSuite` | <https://github.com/nst/JSONTestSuite> | MIT | `1ef36fa` | JSON tests (`test_parsing/{y,n,i}_*.json`) |
| `dep/json5-tests` | <https://github.com/json5/json5-tests> | MIT | `ceb24d4` | JSON5 tests |
| `dep/yaml-test-suite` | <https://github.com/yaml/yaml-test-suite> | MIT | `6ad3d2c` (`data` branch, = tag `data-2022-01-17`) | YAML corpus test (`<ID>/in.yaml`, `in.json`, `error`) |
| `dep/json_test_data` | <https://github.com/nlohmann/json_test_data> | none (no LICENSE file; the README names licenses of some subfolders only); fetch-only, never commit or copy into inline tests | `a015e5b` (tag `v3.2.0`; 42 `*.json.ubjson` files, 6 `*.json.bson` files) | UBJSON and BSON corpus tests (`**/*.json.ubjson`, `**/*.json.bson` and the `.json` twin) |
| `dep/bson-corpus` | <https://github.com/mongodb/specifications>, `source/bson-corpus` only | CC BY-NC-SA 3.0 (`LICENSE.md`); fetch-only, never commit or copy into inline tests | `4597fe9` (2026-11-27; 31 `tests/*.json` files: 731 valid cases, 4 with `degenerate_bson`, 75 `decodeErrors`) | BSON corpus test (`source/bson-corpus/tests/*.json`) |
| `dep/csv-spectrum` | <https://github.com/max-mapper/csv-spectrum> | BSD-2-Clause (`package.json`) | `d30e80f` (commit "2.0.0", `package.json` 2.0.0; upstream has no `v2.0.0` tag; 12 `csvs/*.csv` with 12 `json/*.json` twins; 1 twin skip) | CSV corpus test |
| `dep/xmlts` | <https://www.w3.org/XML/Test/>, release tarball `xmlts20130923.tar.gz` (keeps its top folder `xmlconf/`) | mixed Sun, OASIS, IBM, NIST and Edinburgh copyrights (see the catalog files); fetch-only, never commit or copy into inline tests | sha256 `9b61db9f5dbffa545f4b8d78422167083a8568c59bd1129f94138f936cf6fc1f` (641522 bytes; 218 selected tests) | XML corpus test (`xmlconf/xmlconf.xml` and its catalogs) |
| `dep/UnrealEngine` | Unreal Engine source, `Engine/Config/**/*.ini` only | Unreal Engine EULA | 5.8.0, CL 55116800 (`++UE5+Release-5.8`) | Unreal INI tests |

`fetch.py` does not fetch `dep/UnrealEngine`. Copy the `Engine/Config` folder of an Unreal Engine
install or an Unreal game into `dep/UnrealEngine/Engine/Config`.
`fetch.py --tests` prints the same instructions.

Notes:

- toml-test: use `tests/files-toml-1.1.0`, not every file under `tests/`.
- cbor-test-vectors: every `.edn` file has a `.cbor` twin, so the CBOR reader itself loads the
  test files and no EDN parser is needed.
- yaml-test-suite: the test reads the `data` branch (one folder per test ID, or per numbered
  sub-case: `in.yaml`, `in.json`, `error`), not `main`'s `src/*.yaml`. Line breaks in `in.yaml`
  are part of the scalars, so the files must keep LF line endings (the archive does). The `name/`
  and `tags/` index folders are symlinks; the script does not extract them.
- json_test_data: the UBJSON test reads the 42 `*.json.ubjson` files (`json.org` 5,
  `json_nlohmann_tests` 1, `json_roundtrip` 32, `json_tests` 3, `json_testsuite` 1). All 42 use
  the "no optimization" style, and all 42 write back byte for byte with `optimization::none`, so
  the second-path list is empty. The skip list is empty. The `.ubjson` objects have sorted Keys
  (nlohmann's `std::map`); the `.json` twins keep source order, so the JSON-equivalence guard
  ignores the order of distinct Keys. `.bjdata` and other files are not used.
- json_test_data (BSON): the BSON test reads the 6 `*.json.bson` files (`json.org/{1..5}.json.bson`,
  `json_tests/pass3.json.bson`). All 6 write back byte for byte with Interop, and their Native read
  equals the Native JSON read of the `.json` twin (number comparator, free order of distinct Keys).
  The skip list is empty.
- bson-corpus: the test loads `tests/*.json` with the JSON reader and uses only the hex fields
  `canonical_bson`, `degenerate_bson` and `bson`; Extended JSON, `converted_bson` and
  `parseErrors` are ignored. Interop: all 731 `canonical_bson` and all 4 `degenerate_bson` (3
  array, 1 regex) write back as `canonical_bson`, but one skip: `double.json: NaN with payload`
  (lossy: a double folds every NaN to `nan`, so its payload bits are not kept). The other 9
  `lossy` cases (1 double NaN, 8 decimal128) write back byte for byte. No `degenerate_bson` has
  decimal128 at this commit, so the expected decimal128 skip is not needed. Native: all 731
  `canonical_bson` read, write and read back to the same Document. All 75 `decodeErrors` fail in
  both Profiles.
- csv-spectrum: pinned by commit `d30e80f8b99d2eecb3778f1d7b9ed1cb425502ec`, because upstream
  has no `v2.0.0` tag. `csvs/*_crlf.csv` must keep CRLF and the other files LF (the archive keeps
  them). The test reads each `csvs/*.csv` file that has a `json/*.json` twin (all 12 at this
  commit). Each reads with a header as its twin (JSON Native read), and each reads back from its
  written text as the same Document. One skip, for the twin check only: `location_coordinates`
  (the twin is one object, not an array, and its `Contact Phone Number` is `1234567890`, the CSV
  has `2095257564`). Its round trip still runs.
- xmlts: the test reads `xmlconf/xmlconf.xml` (Interop, so the catalog entity references stay
  as written), then each catalog it references, and selects the XML 1.0 Fifth Edition tests
  (no `VERSION` other than `1.0`, no `RECOMMENDATION` other than `XML1.0*`, no `EDITION` without
  `5`) with `TYPE="valid"`, `ENTITIES="none"` and an `OUTPUT` file in the first canonical form
  (not starting with `<!DOCTYPE`): 218 tests. Each takes the canonical guard (the Native read of
  the input equals the Native read of `OUTPUT`, up to the order of XML attributes), the Native
  round trip, and the Interop round trip with stable Interop output. The skip list is empty.

## Using Barraquito in your project

See [Integrate Barraquito into your build](../doc/how-to/integrate.md).
