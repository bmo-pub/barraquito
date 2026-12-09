# Dependencies

Optional location for third-party libraries.

## Boost

The build looks for Boost in this order and prints which one it used:

1. `dep/boost` — an unpacked Boost release (so that `dep/boost/boost/version.hpp` exists)
2. the `BOOST_ROOT` environment variable
3. the compiler's default include paths

The library and its tests use only header-only Boost libraries. The `bqt` tool
([doc/bqt.md](../doc/bqt.md)) and its tests also link the compiled Boost.ProgramOptions library
(ADR 0001). The build checks, for each toolchain and variant, that `boost_program_options` links:
from `stage/lib` or `lib` under `dep/boost` or `BOOST_ROOT` (a built Boost tree), else from the
system library path. The library must be built for the same standard library (so a system Boost
built with libstdc++ does not serve `clang-libcxx`). Without it, the build prints a note and skips
the tool and its tests.

## rapidyaml

The YAML Format uses [rapidyaml](https://github.com/biojppm/rapidyaml). It is optional. Without
it, the build prints a note and skips the YAML library, tests and bench. Everything else builds.

Version: **0.16.0**, the official single-header release asset
`rapidyaml.v0.16.0.singlehdr.hpp`
(sha256 `0d0b8076174cf62f034406b03529fda542ebc9a17506d3bd6d949aedc4bfa6ab`).

To get it:

```sh
mkdir -p dep/rapidyaml
curl -L -o dep/rapidyaml/ryml_all.hpp \
  https://github.com/biojppm/rapidyaml/releases/download/v0.16.0/rapidyaml.v0.16.0.singlehdr.hpp
```

The build looks for `ryml_all.hpp` in this order and prints which one it used:

1. `dep/rapidyaml/ryml_all.hpp`
2. `$RYML_ROOT/ryml_all.hpp`

SCons compiles the header through `dep/rapidyaml.cpp` (it defines `RYML_SINGLE_HDR_DEFINE_NOW`)
into the static library `bin/<config>/lib/rapidyaml` with Barraquito's toolchain, variant and
flags. No CMake is needed. Code that uses YAML links this library.

The build defines `RYML_USE_ASSERT=0` for the library and for every source file. With assertions
on, 0.16.0 parses long single-line flow documents in quadratic time (issue #694). The fix (PR #695)
is not in a release yet. When a release with the fix ships, upgrade to it and remove the define.

## Expat

The XML Format reads through [Expat](https://github.com/libexpat/libexpat) (ADR 0022). It is
optional. Without it, the build prints a note and skips the XML library and the `xml_*` tests.
Everything else builds. There is no fallback to a system Expat (a system `expat.h` fails the
version check in `bq/format/xml/detail/expat.hpp`).

Version: **2.11.0**, the release tarball `expat-2.11.0.tar.gz`
(sha256 `b3e3fcbb629e4d357a9cc0af5b146b85959bcf1cefe87e529d2c0a9234be737f`), MIT license
(`dep/expat/COPYING`). Fetch-only: do not commit it.

To get it:

```sh
curl -L -o expat-2.11.0.tar.gz \
  https://github.com/libexpat/libexpat/releases/download/R_2_11_0/expat-2.11.0.tar.gz
mkdir -p dep/expat
tar xzf expat-2.11.0.tar.gz -C dep/expat --strip-components=1
```

The build looks for `lib/xmlparse.c` in this order and prints which one it used:

1. `dep/expat/lib/xmlparse.c`
2. `$EXPAT_ROOT/lib/xmlparse.c`

SCons compiles `lib/xmlparse.c`, `lib/xmlrole.c`, `lib/xmltok.c`, `lib/xcs.c` and one random
source (`lib/random_getrandom.c` on Linux, `lib/random_arc4random_buf.c` on macOS and BSD,
`lib/random_rand_s.c` on Windows) as C into the static library `bin/<config>/lib/expat`, with
Barraquito's toolchain, variant and flags, the config header `dep/expat_config.h` (tracked in git)
and `XML_STATIC`. No CMake or configure step is needed. Code that uses XML links this library.

## Benchmark baselines: FlexBuffers and zpp_bits

`bqd_bench` compares with two external libraries (doc/bench.md). They are benchmark-only: the
library and the tests never include them. Both are optional. Without one, the build prints a note
and `bqd_bench` builds without its rows. Both are header-only, so there is no build step.
Fetch-only: do not commit them.

| Folder | Library | Version | Tarball sha256 | License |
|---|---|---|---|---|
| `dep/flatbuffers` | [FlatBuffers](https://github.com/google/flatbuffers) (only `include/flatbuffers/flexbuffers.h` and the headers it includes) | **25.12.19** | `f81c3162b1046fe8b84b9a0dbdd383e24fdbcf88583b9cb6028f90d04d90696a` | Apache-2.0 |
| `dep/zpp_bits` | [zpp_bits](https://github.com/eyalz800/zpp_bits) (`zpp_bits.h`) | **4.7.7** | `cb813308e51ad1922c6578759202927c3efa4588227fd9f182934bf1f38ecd4c` | MIT |

To get them:

```sh
curl -L -o flatbuffers-25.12.19.tar.gz \
  https://github.com/google/flatbuffers/archive/refs/tags/v25.12.19.tar.gz
mkdir -p dep/flatbuffers
tar xzf flatbuffers-25.12.19.tar.gz -C dep/flatbuffers --strip-components=1
curl -L -o zpp_bits-4.7.7.tar.gz \
  https://github.com/eyalz800/zpp_bits/archive/refs/tags/v4.7.7.tar.gz
mkdir -p dep/zpp_bits
tar xzf zpp_bits-4.7.7.tar.gz -C dep/zpp_bits --strip-components=1
```

The build looks for each in this order and prints which one it used:

1. `dep/flatbuffers/include/flatbuffers/flexbuffers.h`, else `$FLATBUFFERS_ROOT/include/flatbuffers/flexbuffers.h`
2. `dep/zpp_bits/zpp_bits.h`, else `$ZPP_BITS_ROOT/zpp_bits.h`

SCons adds the include folder (`include/` for FlatBuffers, the root for zpp_bits) as a system
include of the bench programs only, and defines `BQ_BENCH_FLEXBUFFERS=1` or `BQ_BENCH_ZPP_BITS=1`.

zpp_bits has no MSVC in its upstream CI. If it does not build with `msvc-release`, replace it with
[bitsery](https://github.com/fraillt/bitsery) 5.2.5 (MIT, MSVC in CI).

## lz4

[lz4](https://github.com/lz4/lz4) has two uses. Fetch-only: do not commit it.

- **Library dependency of bqz** (ADR 0025), from `lib/` (BSD-2-Clause). It is optional. Without
  it, the build prints a note and skips the bqz library, the `bqz_*` tests and the bqz bench rows.
  Everything else builds, and plain bqd does not change. `formats=bqz` without lz4 is an error.
  There is no fallback to a system lz4.
- **Benchmark baseline**: `src/bench/compress_bench.py` runs the `lz4` CLI from `programs/`
  (GPL-2.0-or-later) as the baseline of the compressed Documents effort (doc/bench.md). It is
  benchmark-only; the library never uses `programs/`. Without the CLI, the script stops with a note.

Version: **1.11.1**, the release tarball `lz4-1.11.1.tar.gz`
(sha256 `683fed08a844ad012196381e40badf80c0bbe4962959761416d41c9e67d77ec7`), BSD-2-Clause
(`lib/`), GPL-2.0-or-later (`programs/`, the CLI).

To get it and build the CLI (`dep/lz4/programs/lz4`; the library needs no build step):

```sh
curl -L -o lz4-1.11.1.tar.gz https://github.com/lz4/lz4/releases/download/v1.11.1/lz4-1.11.1.tar.gz
mkdir -p dep/lz4
tar xzf lz4-1.11.1.tar.gz -C dep/lz4 --strip-components=1
make -C dep/lz4/programs lz4
```

The build looks for `lib/lz4.c` in this order and prints which one it used:

1. `dep/lz4/lib/lz4.c`
2. `$LZ4_ROOT/lib/lz4.c`

SCons adds `<lz4>/lib` as a system include. There is no separate lz4 library:
`src/root/bq/format/bqz/lz4.cpp` includes `lz4.c` and `xxhash.h` (with `XXH_INLINE_ALL`, which
includes `xxhash.c`) and compiles them as C++ into `barraquito` with Barraquito's toolchain,
variant and flags. Every lz4 and xxHash symbol has internal linkage, so a program can link its own
lz4 too (`src/test/bqz_linkage.cpp` checks this). `lz4.cpp` checks the version
(`LZ4_VERSION_NUMBER == 11101`); to upgrade lz4, update that check and the storage sizes in
`bq/format/bqz/detail/lz4.hpp`.

The bench script looks for the CLI in this order: `--lz4=PATH`, the `LZ4` environment variable,
`dep/lz4/programs/lz4`.

## Benchmark tool: lzbench

[lzbench](https://github.com/inikep/lzbench) compares fast compressors in memory for the
compressed Documents effort. It is a standalone tool: the build and the scripts do not use it.
Fetch-only: do not commit it.

Version: **2.4**, the GitHub source archive of tag `v2.4`
(sha256 `5736f395eee62423b2c918ddc920a841d302c4474e4e85ca7c0d4f2ccacd0ee3`), GPL-2.0 or
GPL-3.0 (the bundled codecs keep their own licenses). It bundles lz4/lz4hc 1.10.0 (not the
1.11.1 of `dep/lz4`), zstd 1.5.7, lzav 5.17 and snappy 1.3.1.

To get it and build `dep/lzbench/lzbench` (GCC 14.2: about 75 s with `-j16`):

```sh
curl -L -o lzbench-2.4.tar.gz https://github.com/inikep/lzbench/archive/refs/tags/v2.4.tar.gz
mkdir -p dep/lzbench
tar xzf lzbench-2.4.tar.gz -C dep/lzbench --strip-components=1
make -C dep/lzbench -j$(nproc)
```

## Test corpora

Optional. Each Format's standing unit tests are self-contained; when a corpus below is present,
the build also builds its corpus test and the bench apps use its files when given no paths. Without
it, the build prints a note and skips that corpus test. Corpora are git clones pinned to the commit
below, or tarballs pinned by sha256; a full pass (with the Format spec's skip list) is required
before a Format is delivered.

SCons (the `CORPORA` table in `build/SConstruct`) passes the absolute path of each corpus folder it
finds to the tests and bench apps as a string define:

| Build detects | Define | Effect |
|---|---|---|
| `dep/json/bench/data` | `BQ_CORPUS_JSON_BENCH_DATA` | JSON bench-file round-trip test (`src/test/json_interop.cpp`); `json_bench` default input |
| `dep/JSONTestSuite/test_parsing` | `BQ_CORPUS_JSON_TEST_SUITE` | JSONTestSuite corpus test (`src/test/json_corpus.cpp`) |
| `dep/json5-tests` | `BQ_CORPUS_JSON5_TESTS` | json5-tests corpus test (`src/test/json_corpus.cpp`) |
| `dep/yaml-test-suite` | `BQ_CORPUS_YAML_TEST_SUITE` | yaml-test-suite corpus test (`src/test/yaml_corpus.cpp`; needs rapidyaml) |
| `dep/toml-test`, else `TOML_TEST_ROOT` | `BQ_CORPUS_TOML_TEST` | toml-test corpus test (`src/test/toml_corpus.cpp`; TOML 1.1 list) |
| `dep/cbor-test-vectors`, else `CBOR_TEST_VECTORS_ROOT` | `BQ_CORPUS_CBOR_TEST_VECTORS` | cbor-test-vectors corpus test (`src/test/cbor_corpus.cpp`; Interop reader and writer) |
| `dep/msgpack-test-suite`, else `MSGPACK_TEST_SUITE_ROOT` | `BQ_CORPUS_MSGPACK_TEST_SUITE` | msgpack-test-suite corpus test (`src/test/msgpack_corpus.cpp`; Native and Interop) |
| `dep/json_test_data`, else `JSON_TEST_DATA_ROOT` | `BQ_CORPUS_JSON_TEST_DATA` | json_test_data corpus test (`src/test/ubjson_corpus.cpp`; UBJSON Interop and Native) and the `.bson` part of `src/test/bson_corpus.cpp` (built with `dep/bson-corpus` only) |
| `dep/bson-corpus`, else `BSON_CORPUS_ROOT` | `BQ_CORPUS_BSON_CORPUS` | bson-corpus corpus test (`src/test/bson_corpus.cpp`; BSON Interop and Native) |
| `dep/csv-spectrum`, else `CSV_SPECTRUM_ROOT` | `BQ_CORPUS_CSV_SPECTRUM` | csv-spectrum corpus test (`src/test/csv_corpus.cpp`; header read vs JSON twin, round trip) |
| `dep/xmlts`, else `XMLTS_ROOT` | `BQ_CORPUS_XMLTS` | xmlts corpus test (`src/test/xml_corpus.cpp`; needs Expat; canonical guard, Native and Interop round trips) |
| `dep/UnrealEngine/Engine/Config`, else `UNREAL_ENGINE_ROOT/Engine/Config` | `BQ_CORPUS_UNREAL_ENGINE_CONFIG` | Unreal INI corpus test (`src/test/ue_ini_corpus.cpp`; `UNREAL_ENGINE_ROOT` is an engine root) |

| Folder | Source | License | Pinned | Used by |
|---|---|---|---|---|
| `dep/toml-test` | <https://github.com/toml-lang/toml-test> | MIT | `96fd088` (`main`, v2.2.0 + 19; 1.1 list: 218 valid, 502 invalid) | TOML tests (`tests/`, `tests/files-toml-1.1.0`) |
| `dep/cbor-test-vectors` | <https://github.com/cbor-wg/cbor-test-vectors> | BSD-2-Clause | `7e84843` | CBOR tests (`tests/**/*.cbor`) |
| `dep/msgpack-test-suite` | <https://github.com/kawanet/msgpack-test-suite> | MIT | `e04f6ed` | MessagePack tests (`dist/msgpack-test-suite.json`) |
| `dep/JSONTestSuite` | <https://github.com/nst/JSONTestSuite> | MIT | `1ef36fa` | JSON tests (`test_parsing/{y,n,i}_*.json`) |
| `dep/json5-tests` | <https://github.com/json5/json5-tests> | MIT | `ceb24d4` | JSON5 tests |
| `dep/json` | <https://github.com/boostorg/json> | BSL-1.0 | `e93b106` (boost-1.93.0.beta1) | JSON round trip and bench (`bench/data/*.json`; 12 of 14 files are CRLF on a Windows checkout with `core.autocrlf=true`) |
| `dep/yaml-test-suite` | <https://github.com/yaml/yaml-test-suite> | MIT | `6ad3d2c` (`data` branch, = tag `data-2022-01-17`) | YAML corpus test (`<ID>/in.yaml`, `in.json`, `error`) |
| `dep/json_test_data` | <https://github.com/nlohmann/json_test_data> | none (no LICENSE file; the README names licenses of some subfolders only); fetch-only, never commit or copy into inline tests | `a015e5b` (tag `v3.2.0`; 42 `*.json.ubjson` files, 6 `*.json.bson` files) | UBJSON and BSON corpus tests (`**/*.json.ubjson`, `**/*.json.bson` and the `.json` twin) |
| `dep/bson-corpus` | <https://github.com/mongodb/specifications>, sparse clone of `source/bson-corpus` | CC BY-NC-SA 3.0 (`LICENSE.md`); fetch-only, never commit or copy into inline tests | `4597fe9` (2026-11-27; 31 `tests/*.json` files: 731 valid cases, 4 with `degenerate_bson`, 75 `decodeErrors`) | BSON corpus test (`source/bson-corpus/tests/*.json`) |
| `dep/csv-spectrum` | <https://github.com/max-mapper/csv-spectrum> | BSD-2-Clause (`package.json`) | `d30e80f` (commit "2.0.0", `package.json` 2.0.0; upstream has no `v2.0.0` tag; 12 `csvs/*.csv` with 12 `json/*.json` twins; 1 twin skip) | CSV corpus test |
| `dep/xmlts` | <https://www.w3.org/XML/Test/>, release tarball `xmlts20130923.tar.gz` | mixed Sun, OASIS, IBM, NIST and Edinburgh copyrights (see the catalog files); fetch-only, never commit or copy into inline tests | sha256 `9b61db9f5dbffa545f4b8d78422167083a8568c59bd1129f94138f936cf6fc1f` (641522 bytes; 218 selected tests) | XML corpus test (`xmlconf/xmlconf.xml` and its catalogs) |
| `dep/UnrealEngine` | Unreal Engine source, `Engine/Config/**/*.ini` only | Unreal Engine EULA | 5.8.0, CL 55116800 (`++UE5+Release-5.8`) | Unreal INI tests |

To get them:

```sh
git clone https://github.com/toml-lang/toml-test dep/toml-test && git -C dep/toml-test checkout 96fd088
git clone https://github.com/cbor-wg/cbor-test-vectors dep/cbor-test-vectors && git -C dep/cbor-test-vectors checkout 7e84843
git clone https://github.com/kawanet/msgpack-test-suite dep/msgpack-test-suite && git -C dep/msgpack-test-suite checkout e04f6ed
git clone https://github.com/nst/JSONTestSuite dep/JSONTestSuite && git -C dep/JSONTestSuite checkout 1ef36fa
git clone https://github.com/json5/json5-tests dep/json5-tests && git -C dep/json5-tests checkout ceb24d4
git clone https://github.com/boostorg/json dep/json && git -C dep/json checkout e93b106
git clone https://github.com/nlohmann/json_test_data dep/json_test_data && git -C dep/json_test_data checkout v3.2.0
git clone --filter=blob:none --sparse https://github.com/mongodb/specifications dep/bson-corpus && git -C dep/bson-corpus sparse-checkout set source/bson-corpus && git -C dep/bson-corpus checkout 4597fe9
git clone -c core.autocrlf=false https://github.com/max-mapper/csv-spectrum dep/csv-spectrum && git -C dep/csv-spectrum checkout d30e80f
git clone -c core.autocrlf=false https://github.com/yaml/yaml-test-suite dep/yaml-test-suite && git -C dep/yaml-test-suite checkout 6ad3d2c
```

`dep/xmlts` is a tarball, not a git clone:

```sh
curl -L -o xmlts20130923.tar.gz https://www.w3.org/XML/Test/xmlts20130923.tar.gz
mkdir -p dep/xmlts
tar xzf xmlts20130923.tar.gz -C dep/xmlts
```

`dep/UnrealEngine` needs an Epic Games account linked to GitHub; copy `Engine/Config` from an
engine checkout into `dep/UnrealEngine/Engine/Config`, or set `UNREAL_ENGINE_ROOT` to the
engine checkout (the folder that holds `Engine/Config`).

Notes:

- toml-test: use `tests/files-toml-1.1.0`, not every file under `tests/`.
- cbor-test-vectors: every `.edn` file has a `.cbor` twin, so the CBOR reader itself loads the
  test files and no EDN parser is needed.
- yaml-test-suite: the test reads the `data` branch (one folder per test ID, or per numbered
  sub-case: `in.yaml`, `in.json`, `error`), not `main`'s `src/*.yaml`. Check it out with LF line
  endings (`core.autocrlf=false`): line breaks in `in.yaml` are part of the scalars. The `name/`
  and `tags/` index folders are ignored.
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
  has no `v2.0.0` tag. Check it out with `core.autocrlf=false`: `csvs/*_crlf.csv` must keep CRLF
  and the other files LF. The test reads each `csvs/*.csv` file that has a `json/*.json` twin
  (all 12 at this commit). Each reads with a header as its twin (JSON Native read), and each
  reads back from its written text as the same Document. One skip, for the twin check only: `location_coordinates` (the twin is one
  object, not an array, and its `Contact Phone Number` is `1234567890`, the CSV has
  `2095257564`). Its round trip still runs.
- xmlts: the test reads `xmlconf/xmlconf.xml` (Interop, so the catalog entity references stay
  as written), then each catalog it references, and selects the XML 1.0 Fifth Edition tests
  (no `VERSION` other than `1.0`, no `RECOMMENDATION` other than `XML1.0*`, no `EDITION` without
  `5`) with `TYPE="valid"`, `ENTITIES="none"` and an `OUTPUT` file in the first canonical form
  (not starting with `<!DOCTYPE`): 218 tests. Each takes the canonical guard (the Native read of
  the input equals the Native read of `OUTPUT`, up to the order of XML attributes), the Native
  round trip, and the Interop round trip with stable Interop output. The skip list is empty.
