# Dependencies reference

Third-party packages for the library, the tests and the benchmarks: where they come from, their
licenses and how the build uses them. The `build/*.toml` manifests pin the versions; this page
does not repeat them. For the fetch command and the lookup, see
[Build reference: Dependencies](build.md#dependencies).

| Manifest | Packages | Install |
|---|---|---|
| `build/tinydep.toml` | library: Boost, Expat, lz4, rapidyaml | `scons fetch` |
| `build/tests.toml` | test corpora | `scons fetch --tests` |
| `build/benchmark.toml` | benchmark baselines | `scons fetch --benchmark` |
| `build/benchmark-data.toml` | benchmark data folders | `scons fetch --benchmark` |
| `build/manual.toml` | UnrealEngine | you copy it yourself |

- Each package goes to `build/dep/<name>`. To use your own copy, set its `BQ_<NAME>_ROOT`
  variable to its folder, or put the copy in `build/dep/<name>` (tinydep does not replace a folder
  without its marker, unless you give `--force`). A folder counts only when it holds the probe file
  of the manifest entry.
- `build/dep/<name>` holds sources only. SCons builds them with Barraquito's toolchain, variant
  and flags.
- Do not commit `build/dep/`. Barraquito's own glue files for the private libraries are in
  `src/glue/`.

## Boost

[boostorg/boost](https://github.com/boostorg/boost), release asset
`boost-<version>-b2-nodocs.tar.xz`. License BSL-1.0 (`LICENSE_1_0.txt`). Required, version 1.83 or
later (a `static_assert` in `bq/detail/boost_version.hpp`). The package keeps `boost/`,
`libs/program_options/src/` and `LICENSE_1_0.txt`.

- The library and its tests use only header-only Boost libraries.
- SCons compiles the sources in `libs/program_options/src` into the static library
  `bin/<build_name>/lib/boost_program_options`. It links only into the `bqt` tool
  ([`bqt` reference](bqt.md)), the test program and the `benchmark` program, never into the
  library. There is no `b2` step.
- Boost is part of the public interface: `bq::doc` holds Boost.Intrusive and Boost.Container
  types. Programs must use the Boost headers that Barraquito was built with. A mismatch fails the
  link with an undefined `bq_boost_<BOOST_VERSION>` symbol.
- MSVC builds define `BOOST_ALL_NO_LIB`, so there is no Boost auto-linking.

## rapidyaml

[biojppm/rapidyaml](https://github.com/biojppm/rapidyaml), the single-header release asset,
installed as `build/dep/rapidyaml/ryml_all.hpp`. License MIT. The YAML Format needs it. Without it,
the build skips the YAML library and its tests.

rapidyaml is private to `barraquito`:

- `src/glue/ryml_private.hpp` renames the namespaces `c4`, `ryml` and `fast_float` to `bq_c4`,
  `bq_ryml` and `bq_fast_float`, then includes `ryml_all.hpp`. It is the only file that includes
  it. The fetched header is not changed.
- SCons compiles `src/glue/rapidyaml.cpp` (it defines `RYML_SINGLE_HDR_DEFINE_NOW`) and the YAML
  `.cpp` files with the rapidyaml include path, and folds the objects into `barraquito`. No public
  header includes rapidyaml, so programs do not need it, and a program can link its own rapidyaml
  (`src/test/yaml_linkage.cpp` checks this).

The build defines `RYML_USE_ASSERT=0` for rapidyaml and the files that include it. With assertions
on, rapidyaml 0.16.0 parses long single-line flow documents in quadratic time (issue #694). The fix
(PR #695) is not in a release yet. When a release with the fix ships, upgrade to it and remove the
define.

## Expat

[libexpat/libexpat](https://github.com/libexpat/libexpat), release tarball
`expat-<version>.tar.gz`. License MIT (`COPYING`). The package keeps `lib/` and `COPYING`. The XML
Format needs it. Without it, the build skips the XML library and the `xml_*` tests. The code needs
Expat 2.9.0 or later (the `*64` location API; a `static_assert` in `bq/format/xml/expat.cpp`).

SCons compiles `lib/xmlparse.c`, `lib/xmlrole.c`, `lib/xmltok.c`, `lib/xcs.c` and one random source
(`lib/random_getrandom.c` on Linux, `lib/random_arc4random_buf.c` on macOS and BSD,
`lib/random_rand_s.c` on Windows) as C, with the config header `src/glue/expat_config.h` and
`XML_STATIC`. No CMake or configure step is needed.

Expat is private to `barraquito`:

- `src/glue/expat_rename.h` has one `#define X bq_X` for each external Expat symbol. SCons
  force-includes it when it compiles Expat and the XML `.cpp` files, and folds the objects into
  `barraquito`.
- No public header includes `expat.h`, so programs do not need it, and a program can link its own
  Expat (`src/test/xml_linkage.cpp` checks this).
- When an Expat upgrade adds a symbol, the symbol check of the library build fails and prints the
  `#define` line to add to `src/glue/expat_rename.h`.

## lz4

[lz4/lz4](https://github.com/lz4/lz4), release tarball `lz4-<version>.tar.gz`. License
BSD-2-Clause (`lib/`, `LICENSE`). The package keeps `lib/` and `LICENSE`. The bqz Format needs it.
Without it, the build skips the bqz library, the `bqz_*` tests and the bqz, `json+lz4` and
`msgpack+lz4` benchmark rows; plain bqd does not change. `formats=bqz` without lz4 is an error.

There is no separate lz4 library: `src/root/bq/format/bqz/lz4.cpp` includes `lz4.c` and
`xxhash.h` (with `XXH_INLINE_ALL`) and compiles them as C++ into `barraquito`. Every lz4 and xxHash
symbol has internal linkage, so a program can link its own lz4 too (`src/test/bqz_linkage.cpp`
checks this). `bq/format/bqz/detail/lz4.hpp` holds storage for the lz4 state; `lz4.cpp` checks its
size and alignment. Update the storage when an lz4 upgrade breaks that check.

## Benchmark baselines

The `benchmark` program compares with third-party libraries. Only the `benchmark` program sees
them, as system includes, with a `BQ_BENCHMARK_<NAME>=1` define. Without one, the program builds
without its rows, and a note line in the result file names it. All are header-only (pugixml in its
header-only mode).

| Package | Library | Define | Keeps | License |
|---|---|---|---|---|
| `rapidjson` | [RapidJSON](https://github.com/Tencent/rapidjson), a `master` commit (the last release, 1.1.0, is from 2016) | `BQ_BENCHMARK_RAPIDJSON` | `include/`, `license.txt` | MIT |
| `nlohmann_json` | [nlohmann/json](https://github.com/nlohmann/json), the single header | `BQ_BENCHMARK_NLOHMANN_JSON` | `single_include/`, `LICENSE.MIT` | MIT |
| `msgpack` | [msgpack-cxx](https://github.com/msgpack/msgpack-c) (the `cpp-*` release), built with `MSGPACK_NO_BOOST` | `BQ_BENCHMARK_MSGPACK` | `include/`, `LICENSE_1_0.txt` | BSL-1.0 |
| `pugixml` | [pugixml](https://github.com/zeux/pugixml), with `PUGIXML_HEADER_ONLY` | `BQ_BENCHMARK_PUGIXML` | `src/`, `LICENSE.md` | MIT |

Boost.JSON (part of Boost) is the other baseline.

## Benchmark data folders

| Package | Variable | Content | License |
|---|---|---|---|
| `boost-json-data` | `BQ_BOOST_JSON_DATA_ROOT` | the 14 Boost.JSON benchmark data files (`libs/json/bench/data` of the Boost release; the same download as `boost`) and `LICENSE_1_0.txt` | BSL-1.0 |
| `benchmark-data` | `BQ_BENCHMARK_DATA_ROOT` | the benchmark data archive: `*.bqd` samples and a `README.md` | see its `README.md` |

The `benchmark-data` archive is not published yet, so its manifest entry has no `fetch`, and
`scons fetch --benchmark` exits with status 1. Put the samples in `build/dep/benchmark-data/` (with
a `README.md`), or set `BQ_BENCHMARK_DATA_ROOT`. The build compiles the folders that it finds into
the `benchmark` program (see [`benchmark` reference: Data folders](benchmark.md#data-folders)).
The JSON round-trip test (`src/test/json_interop.cpp`) also reads `boost-json-data`, through the
define `BQ_CORPUS_JSON_BENCH_DATA`.

## Test corpora

Optional. Get them with `scons fetch --tests`. Each Format's standing unit tests are
self-contained. When a corpus is present, the build also builds its corpus test. Without it, the
build prints a note and skips that corpus test. A full pass (with the Format spec's skip list) is
required before a Format is delivered. Each corpus comes from a commit archive or a release
tarball with its sha256. Archives keep the line endings of the upstream files, so `core.autocrlf`
does not apply.

SCons (the `DEPENDENCY_USES` table in `build/SConstruct`) passes the absolute path of each corpus
folder that it finds to the tests as a string define:

| Package (folder used) | Variable | Define | Effect |
|---|---|---|---|
| `JSONTestSuite` (`test_parsing`) | `BQ_JSON_TEST_SUITE_ROOT` | `BQ_CORPUS_JSON_TEST_SUITE` | JSONTestSuite corpus test (`src/test/json_corpus.cpp`) |
| `json5-tests` | `BQ_JSON5_TESTS_ROOT` | `BQ_CORPUS_JSON5_TESTS` | json5-tests corpus test (`src/test/json_corpus.cpp`) |
| `yaml-test-suite` | `BQ_YAML_TEST_SUITE_ROOT` | `BQ_CORPUS_YAML_TEST_SUITE` | yaml-test-suite corpus test (`src/test/yaml_corpus.cpp`; needs rapidyaml) |
| `toml-test` | `BQ_TOML_TEST_ROOT` | `BQ_CORPUS_TOML_TEST` | toml-test corpus test (`src/test/toml_corpus.cpp`; TOML 1.1 list) |
| `cbor-test-vectors` | `BQ_CBOR_TEST_VECTORS_ROOT` | `BQ_CORPUS_CBOR_TEST_VECTORS` | cbor-test-vectors corpus test (`src/test/cbor_corpus.cpp`; Interop reader and writer) |
| `msgpack-test-suite` | `BQ_MSGPACK_TEST_SUITE_ROOT` | `BQ_CORPUS_MSGPACK_TEST_SUITE` | msgpack-test-suite corpus test (`src/test/msgpack_corpus.cpp`; Native and Interop) |
| `json_test_data` | `BQ_JSON_TEST_DATA_ROOT` | `BQ_CORPUS_JSON_TEST_DATA` | json_test_data corpus test (`src/test/ubjson_corpus.cpp`; UBJSON Interop and Native) and the `.bson` part of `src/test/bson_corpus.cpp` (built with `bson-corpus` only) |
| `bson-corpus` | `BQ_BSON_CORPUS_ROOT` | `BQ_CORPUS_BSON_CORPUS` | bson-corpus corpus test (`src/test/bson_corpus.cpp`; BSON Interop and Native) |
| `csv-spectrum` | `BQ_CSV_SPECTRUM_ROOT` | `BQ_CORPUS_CSV_SPECTRUM` | csv-spectrum corpus test (`src/test/csv_corpus.cpp`; header read vs JSON twin, round trip) |
| `xmlts` | `BQ_XMLTS_ROOT` | `BQ_CORPUS_XMLTS` | xmlts corpus test (`src/test/xml_corpus.cpp`; needs Expat; canonical guard, Native and Interop round trips) |
| `UnrealEngine` (`Engine/Config`) | `BQ_UNREAL_ENGINE_ROOT` (an engine root) | `BQ_CORPUS_UNREAL_ENGINE_CONFIG` | Unreal INI corpus test (`src/test/ue_ini_corpus.cpp`) |

| Package | Source | License | Used by |
|---|---|---|---|
| `toml-test` | <https://github.com/toml-lang/toml-test> | MIT | TOML tests (`tests/`, `tests/files-toml-1.1.0`; 1.1 list: 218 valid, 502 invalid) |
| `cbor-test-vectors` | <https://github.com/cbor-wg/cbor-test-vectors> | BSD-2-Clause | CBOR tests (`tests/**/*.cbor`) |
| `msgpack-test-suite` | <https://github.com/kawanet/msgpack-test-suite> | MIT | MessagePack tests (`dist/msgpack-test-suite.json`) |
| `JSONTestSuite` | <https://github.com/nst/JSONTestSuite> | MIT | JSON tests (`test_parsing/{y,n,i}_*.json`) |
| `json5-tests` | <https://github.com/json5/json5-tests> | MIT | JSON5 tests |
| `yaml-test-suite` | <https://github.com/yaml/yaml-test-suite>, `data` branch | MIT | YAML corpus test (`<ID>/in.yaml`, `in.json`, `error`) |
| `json_test_data` | <https://github.com/nlohmann/json_test_data> | none (no LICENSE file; the README names licenses of some subfolders only); fetch-only, never commit or copy into inline tests | UBJSON and BSON corpus tests (`**/*.json.ubjson`, `**/*.json.bson` and the `.json` twin; 42 `*.json.ubjson` files, 6 `*.json.bson` files) |
| `bson-corpus` | <https://github.com/mongodb/specifications>, `source/bson-corpus` only | CC BY-NC-SA 3.0 (`LICENSE.md`); fetch-only, never commit or copy into inline tests | BSON corpus test (`source/bson-corpus/tests/*.json`; 31 files: 731 valid cases, 4 with `degenerate_bson`, 75 `decodeErrors`) |
| `csv-spectrum` | <https://github.com/max-mapper/csv-spectrum> | BSD-2-Clause (`package.json`) | CSV corpus test (12 `csvs/*.csv` with 12 `json/*.json` twins; 1 twin skip) |
| `xmlts` | <https://www.w3.org/XML/Test/>, release tarball `xmlts<date>.tar.gz` (keeps its top folder `xmlconf/`) | mixed Sun, OASIS, IBM, NIST and Edinburgh copyrights (see the catalog files); fetch-only, never commit or copy into inline tests | XML corpus test (`xmlconf/xmlconf.xml` and its catalogs; 218 selected tests) |
| `UnrealEngine` | Unreal Engine source, `Engine/Config/**/*.ini` only | Unreal Engine EULA | Unreal INI tests |

`scons fetch` does not fetch `UnrealEngine`. Copy the `Engine/Config` folder of an Unreal Engine
install or an Unreal game into `build/dep/UnrealEngine/Engine/Config`, or set
`BQ_UNREAL_ENGINE_ROOT` to the engine root. Without it, the build prints the same instructions.

The test counts in the notes below are for the versions that `build/tests.toml` pins. A corpus
test checks its count and names the package in the failure message.

Notes:

- toml-test: use `tests/files-toml-1.1.0`, not every file under `tests/`.
- cbor-test-vectors: every `.edn` file has a `.cbor` twin, so the CBOR reader itself loads the
  test files and no EDN parser is needed.
- yaml-test-suite: the test reads the `data` branch (one folder per test ID, or per numbered
  sub-case: `in.yaml`, `in.json`, `error`), not `main`'s `src/*.yaml`. Line breaks in `in.yaml`
  are part of the scalars, so the files must keep LF line endings (the archive does). The `name/`
  and `tags/` index folders are symlinks; tinydep does not copy them.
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
  decimal128 in the pinned version, so the expected decimal128 skip is not needed. Native: all 731
  `canonical_bson` read, write and read back to the same Document. All 75 `decodeErrors` fail in
  both Profiles.
- csv-spectrum: the manifest names a commit archive, because upstream has no `v2.0.0` tag.
  `csvs/*_crlf.csv` must keep CRLF and the other files LF (the archive keeps them). The test reads
  each `csvs/*.csv` file that has a `json/*.json` twin (all 12 in the pinned version). Each reads
  with a header as its twin (JSON Native read), and each reads back from its written text as the
  same Document. One skip, for the twin check only: `location_coordinates` (the twin is one
  object, not an array, and its `Contact Phone Number` is `1234567890`, the CSV has `2095257564`).
  Its round trip still runs.
- xmlts: the test reads `xmlconf/xmlconf.xml` (Interop, so the catalog entity references stay
  as written), then each catalog it references, and selects the XML 1.0 Fifth Edition tests
  (no `VERSION` other than `1.0`, no `RECOMMENDATION` other than `XML1.0*`, no `EDITION` without
  `5`) with `TYPE="valid"`, `ENTITIES="none"` and an `OUTPUT` file in the first canonical form
  (not starting with `<!DOCTYPE`): 218 tests. Each takes the canonical guard (the Native read of
  the input equals the Native read of `OUTPUT`, up to the order of XML attributes), the Native
  round trip, and the Interop round trip with stable Interop output. The skip list is empty.

## Related

- [Build reference](build.md)
- [Integrate Barraquito into your build](../how-to/integrate.md)
- ADR 0029: dependencies are fetched by tinydep from per-group manifests
