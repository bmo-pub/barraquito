# Build reference

Barraquito is a compiled C++23 library. The build uses SCons (`build/SConstruct`). To use the
library in your own build system, see [Integrate Barraquito into your build](../how-to/integrate.md).

```sh
python build/fetch.py                       # once: get the dependencies into dep/
cd build
scons toolchain=gcc variant=release         # the default targets: the tests and bqt
```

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
| `crt` | `dynamic`, `static` | `dynamic` | `static` links the C and C++ runtime into the programs (`/MT` on MSVC, `-static` on GCC and Clang), for a [benchmark binary](../how-to/benchmark/run-the-benchmark.md#run-it-on-another-machine) that runs on other machines. Needs `link=static`; the output folders get the suffix `-static-crt` |
| `sanitize` | boolean | `true` | AddressSanitizer and UBSan in `debug` builds (GCC and Clang) |
| `formats` | a comma-separated list of Format names, `all`, `none` | `all` | the Formats to build |

A Format that needs a missing optional dependency is skipped with a note. When you name it in
`formats` explicitly, the build stops with an error.

## Targets

| Target | Builds |
|---|---|
| `library` | the library |
| `bqt` | the [`bqt`](bqt.md) tool |
| `test` | the unit tests, then runs them |
| `examples` | the programs in `src/examples` |
| `benchmark` | the [benchmark](../explanation/benchmarks.md) program, from `src/benchmark/` |
| `run_benchmark` | builds `benchmark`, then runs it with no arguments: the default (full) run, about 16 min. SCons runs it in `build/`, so the result file is `build/result-<host>.txt` |
| `benchmark_smoke` | builds `benchmark` and `bqt`, then runs `build/benchmark_smoke.py`: the program on a small data folder with tiny timing values |
| `fetch` | runs `build/fetch.py`; `scons fetch --all` passes the option on |

With no target, SCons builds the tests and `bqt`.

## Output

| Path | Content |
|---|---|
| `bin/<config>/lib/` | `libbarraquito.a`, or `barraquito.lib` on MSVC; `boost_program_options` for the tool |
| `bin/<config>/tool/bqt` | the tool |
| `bin/<config>/test/barraquito_test` | the test program |
| `bin/<config>/examples/` | the example programs |
| `bin/<config>/benchmark/benchmark` | the benchmark program |
| `build/<config>/` | object files |

`<config>` is `<toolchain>-<variant>`, for example `gcc-release`. With `link=shared`, the folders
are `<config>-shared`.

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

Every dependency comes from `dep/<name>`, or from the folder in its `BQ_<NAME>_ROOT` environment
variable. The build never searches the system paths. `build/fetch.py` downloads the versions that
`build/deps.lock` pins. Details: [dep/README.md](../../dep/README.md).

| Dependency | Folder | Variable | Needed for | Kind |
|---|---|---|---|---|
| Boost 1.83 or later (Container, Intrusive) | `dep/boost` | `BQ_BOOST_ROOT` | everything | public, header-only, required |
| Boost.ProgramOptions | `dep/boost` | | `bqt`, the tests and `benchmark`; compiled from the Boost sources | private |
| lz4 | `dep/lz4` | `BQ_LZ4_ROOT` | bqz | private, optional |
| rapidyaml | `dep/rapidyaml` | `BQ_RYML_ROOT` | YAML | private, optional |
| Expat | `dep/expat` | `BQ_EXPAT_ROOT` | XML | private, optional |

- **Private** dependencies are compiled into `barraquito` under `bq_` names or with internal
  linkage. No public header includes them. Your program can link its own copies.
- **Boost is public.** Barraquito types hold Boost types, so your program must use the same Boost
  headers as the library. `<bq/doc.hpp>` refers to the symbol `bq_boost_<BOOST_VERSION>` of your
  Boost headers, and the library defines the symbol for its own version. When the versions
  differ, the link fails with that symbol name.
- The library build checks its symbols. A strong symbol outside `bq::`, `bq_` and `bq_c4::` fails
  the build.

| `scons fetch` / `build/fetch.py` option | Effect |
|---|---|
| none | install the library dependencies that the lock pins |
| `--tests` | also install the test corpora |
| `--benchmark` | also install the benchmark baselines and copy the Boost.JSON data into `dep/benchmark-data/boost-json/` |
| `--all` | install everything |
| `--check` | list newer library releases; change nothing |
| `--update` | move each library dependency in the lock to its newest release; install nothing |
| `--force` | also replace folders that have no stamp (your own copies) |

The benchmark data folder is `dep/benchmark-data/`. `--benchmark` fills only its `boost-json/`
sub-folder; get the other files from the benchmark data archive. The build compiles the absolute
path of the folder into `benchmark` as its last fallback (see
[Benchmarks: Data](../explanation/benchmarks.md#data)).

## Preprocessor macros

| Macro | Set by | Meaning |
|---|---|---|
| `BQ_FORMAT_<NAME>` | the build (`1` or `0`) | the Format is built. `<NAME>` is `BQD`, `BQZ`, `JSON`, `YAML`, `TOML`, `UE_INI`, `XML`, `CBOR`, `MSGPACK`, `BSON`, `UBJSON`, `CSV` |
| `BQ_SHARED_LINK` | you | your code links the shared library |
| `BQ_SHARED_BUILD` | the build | the shared library itself is compiled |
| `BOOST_ALL_NO_LIB` | you, on MSVC | turns off Boost auto-linking |

## Tests

`scons test` builds and runs `bin/<config>/test/barraquito_test` (Boost.Test). Run the program
directly to pass Boost.Test options, for example `--run_test=fieldset` or `--log_level=warning`.
Tests that need a corpus build only when the corpus is in `dep/` (`python build/fetch.py --tests`).
