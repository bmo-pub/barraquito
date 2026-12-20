# Build reference

Barraquito is a compiled C++23 library. The build uses SCons (`build/SConstruct`). To use the
library in your own build system, see [Integrate Barraquito into your build](../how-to/integrate.md).

```sh
cd build
scons fetch                                 # once: get the dependencies into build/dep/
scons toolchain=gcc variant=release         # the default targets: the tests and bqt
```

You need Python 3.11 or later and SCons. The build stops on an older Python.

## Compilers

| Toolchain | Compiler | Standard library | Flags |
|---|---|---|---|
| `gcc` | `g++` | libstdc++ | `-std=c++23 -Wall -Wextra -Wpedantic` |
| `clang` | `clang++` | libstdc++ | as `gcc` |
| `clang-libcxx` | `clang++` | libc++ 19 or newer (`-stdlib=libc++`) | as `gcc` |
| `msvc` | `cl` | MSVC STL | `/std:c++latest /EHsc /permissive- /W4 /Zc:__cplusplus /utf-8 /bigobj /Zc:preprocessor`, `BOOST_ALL_NO_LIB` |

The library uses C++26 features only behind feature-test macros.

## Variables

| Variable | Values | Default | Meaning |
|---|---|---|---|
| `toolchain` | `gcc`, `clang`, `clang-libcxx`, `msvc` | `msvc` on Windows, else `gcc` | the compiler and standard library |
| `variant` | `debug`, `release` | `debug` | `debug`: no optimization, debug info (`/MDd` on MSVC). `release`: `-O2` or `/O2`, `NDEBUG` (`/MD` on MSVC) |
| `link` | `static`, `shared` | `static` | the library kind |
| `crt` | `dynamic`, `static` | `dynamic` | `static` links the C and C++ runtime into the programs (`/MT` on MSVC, `-static` on GCC and Clang), for a [benchmark binary](../how-to/benchmark/run-the-benchmark.md#build-the-program) that runs on other machines. Needs `link=static`; the output folders get the suffix `-static-crt` |
| `sanitize` | boolean | `true` | AddressSanitizer and UBSan in `debug` builds (GCC and Clang) |
| `formats` | a comma-separated list of Format names, `all`, `none` | `all` | the Formats to build |
| `cxxflags` | space-separated compiler flags | empty | extra flags for every C++ file |
| `cflags` | space-separated compiler flags | empty | extra flags for every C file (Expat) |
| `linkflags` | space-separated linker flags | empty | extra flags for every program and the shared library |

The build puts `cxxflags` and `cflags` after all of its own compile flags, so your values win
where the compiler takes the last flag (for example `cxxflags=-O3` after the `-O2` of
`variant=release`). `linkflags` comes after the build's own link flags and before the object
files and libraries. Flags that change the ABI (for example `-D_GLIBCXX_DEBUG` or `-march`) must
match the program that links the library; the build gives them to the library, the tool, the
tests and the examples alike. The output folders do not change with these flags.

A Format that needs a missing optional dependency is skipped with a note. When you name it in
`formats` explicitly, the build stops with an error.

## Targets

| Target | Builds |
|---|---|
| `library` | the library |
| `bqt` | the [`bqt`](bqt.md) tool |
| `test` | the unit tests, then runs them |
| `examples` | the programs in `src/examples` |
| `benchmark` | the [`benchmark`](benchmark.md) program, from `src/benchmark/` |
| `run_benchmark` | builds `benchmark`, then runs it with no arguments: the default (full) run, about 16 min. SCons runs it in `build/`, so the result file is `build/result-<host>.txt` |
| `benchmark_smoke` | builds `benchmark` and `bqt`, then runs `build/benchmark_smoke.py`: the program on a small data folder with tiny timing values |
| `fetch` | installs the dependencies with tinydep; see [Fetch](#fetch) |

With no target, SCons builds the tests and `bqt`.

## Output

| Path | Content |
|---|---|
| `bin/<build_name>/lib/` | `libbarraquito.a`, or `barraquito.lib` on MSVC; `boost_program_options` for the tool |
| `bin/<build_name>/tool/bqt` | the tool |
| `bin/<build_name>/test/barraquito_test` | the test program |
| `bin/<build_name>/examples/` | the example programs |
| `bin/<build_name>/benchmark/benchmark` | the benchmark program |
| `build/intermediate/<build_name>/` | temporary build files: object files, copies for variant folders |

`<build_name>` is `<toolchain>-<variant>`, for example `gcc-release`. With `link=shared`, it gets
the suffix `-shared`; with `crt=static`, the suffix `-static-crt`.

`bin/<build_name>/` and `src/root/` are the public paths: a binding repo can rely on them. The
content of `build/intermediate/` can change at any time.

## Shared library

| Platform | Files |
|---|---|
| Linux | `libbarraquito.so.0.1` (the soname changes with every version) |
| Windows | `barraquito.dll` and its import library `barraquito.lib` |

- Define `BQ_SHARED_LINK` when you compile code that includes Barraquito headers and links the
  shared library. The build defines `BQ_SHARED_BUILD` for the library itself.
- There is no ABI promise. Rebuild your program on every upgrade.
- On Linux, the library hides the symbols of its private dependencies (`-Wl,--exclude-libs,ALL`).

## Dependencies

Every dependency comes from the folder that its `BQ_<NAME>_ROOT` environment variable names, else
from `build/dep/<name>`. The build never searches the system paths. The `build/*.toml` manifests
pin the versions. Sources, licenses and test notes:
[Dependencies reference](dependencies.md).

| Dependency | Folder | Variable | Needed for | Kind |
|---|---|---|---|---|
| Boost 1.83 or later (Container, Intrusive) | `build/dep/boost` | `BQ_BOOST_ROOT` | everything | public, header-only, required |
| Boost.ProgramOptions | `build/dep/boost` | | `bqt`, the tests and `benchmark`; compiled from the Boost sources | private |
| lz4 | `build/dep/lz4` | `BQ_LZ4_ROOT` | bqz | private, optional |
| rapidyaml | `build/dep/rapidyaml` | `BQ_RYML_ROOT` | YAML | private, optional |
| Expat | `build/dep/expat` | `BQ_EXPAT_ROOT` | XML | private, optional |

- **Private** dependencies are compiled into `barraquito` under `bq_` names or with internal
  linkage. No public header includes them. Your program can link its own copies.
- **Boost is public.** Barraquito types hold Boost types, so your program must use the same Boost
  headers as the library. `<bq/doc.hpp>` refers to the symbol `bq_boost_<BOOST_VERSION>` of your
  Boost headers, and the library defines the symbol for its own version. When the versions
  differ, the link fails with that symbol name.
- The library build checks its symbols. A strong symbol outside `bq::`, `bq_` and `bq_c4::` fails
  the build.

The build prints one line for each package that it uses:

```text
barraquito: gcc-release
barraquito: boost (/path/to/build/dep/boost) [managed]
barraquito: corpus toml-test (/path/to/toml-test)
```

`[managed]` marks a folder that tinydep installed and can replace. A folder without the mark is
yours: a `BQ_<NAME>_ROOT` folder or your own copy in `build/dep/<name>`. Without Boost, the build stops. Without an optional package,
it prints a note with the fetch command and skips what needs the package. When a managed folder
does not match its manifest entry, the build prints a note (`<name>: out of date`) with the fetch
command, and uses the folder.

### Fetch

`scons fetch` is the only step that uses the network. It runs
[tinydep](https://github.com/bmo-pub/tinydep) on the manifests of the groups that you select, and
never builds. A group is the set of packages that one `build/*.toml` manifest lists.

| Option | Manifests | Installs |
|---|---|---|
| none | `build/tinydep.toml` | the library dependencies |
| `--tests` | also `build/tests.toml` | also the test corpora |
| `--benchmark` | also `build/benchmark.toml`, `build/benchmark-data.toml` | also the benchmark baselines and data folders |
| `--all` | the four above | everything that can be fetched |
| `--force` | | also replace folders that tinydep did not install (your own copies) |

- When `build/tinydep.py` is missing, `scons fetch` downloads the latest tinydep release into it.
  It never replaces the file. To update tinydep, delete the file and run `scons fetch`. Without
  the file, every other target stops with "run `scons fetch`".
- tinydep keeps its downloads in `build/.cache/`. You can delete it at any time.
- The exit status is tinydep's: 1 when a package failed. The `benchmark-data` archive is not
  published yet, so `--benchmark` and `--all` exit with 1 (see
  [Dependencies reference: Benchmark data folders](dependencies.md#benchmark-data-folders)).
- `build/manual.toml` lists the packages that you supply yourself (UnrealEngine). `scons fetch`
  never reads it.
- Git ignores `build/dep/`, `build/.cache/`, `build/intermediate/` and `build/tinydep.py`.

The build compiles the absolute paths of the benchmark data folders that it finds into
`benchmark` as its last fallback (see [`benchmark` reference: Data folders](benchmark.md#data-folders)).

## Preprocessor macros

| Macro | Set by | Meaning |
|---|---|---|
| `BQ_FORMAT_<NAME>` | the build (`1` or `0`) | the Format is built. `<NAME>` is `BQD`, `BQZ`, `JSON`, `YAML`, `TOML`, `UE_INI`, `XML`, `CBOR`, `MSGPACK`, `BSON`, `UBJSON`, `CSV` |
| `BQ_SHARED_LINK` | you | your code links the shared library |
| `BQ_SHARED_BUILD` | the build | the shared library itself is compiled |
| `BOOST_ALL_NO_LIB` | you, on MSVC | turns off Boost auto-linking |

## Tests

`scons test` builds and runs `bin/<build_name>/test/barraquito_test` (Boost.Test). Run the program
directly to pass Boost.Test options, for example `--run_test=fieldset` or `--log_level=warning`.
Tests that need a corpus build only when the build finds the corpus (`scons fetch --tests`).

The SCons script has its own unit tests. In `build/`, run
`python3 -m unittest sconstruct_test symbol_guard_test`. They need `scons` on `PATH`. The lookup
tests also need a tinydep script: the file that `TINYDEP_SCRIPT` names, or `build/tinydep.py`
(`scons fetch` downloads it). Without one, they are skipped.
