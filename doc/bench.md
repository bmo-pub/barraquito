# Benchmarks

Each `.cpp` file in `src/bench/` is one standalone benchmark program. The build makes one binary
per file, with the same name, in `bin/<config>/bench/`. Benchmarks are reports only: there are no
thresholds. Library code added for speed must not complicate the system much (for example the
bulk character runs of the JSON emitter).

| Benchmark | Source | Description |
|---|---|---|
| `json_bench` | `src/bench/json_bench.cpp` | [JSON speed report](json_bench.md), against Boost.JSON |
| `yaml_bench` | `src/bench/yaml_bench.cpp` | [YAML binary read report](yaml_bench.md), against `bq::json` |
| `cbor_bench` | `src/bench/cbor_bench.cpp` | Native CBOR write of each file of the JSON bench corpus (or of the files given as arguments), one Document per file, in MiB/s (median of 5 runs of 0.3 s), to three outputs: a `back_inserter` of `std::vector<std::byte>` (buffered), and sized `std::vector<std::byte>` and `std::vector<std::uint8_t>` (both one element at a time). A `back_inserter` of `std::vector<std::uint8_t>` is not an accepted output (ADR 0019) |
| `stream_buffer_bench` | `src/bench/stream_buffer_bench.cpp` | `std::filebuf::sgetn` into the thread-local stream buffer (ADR 0050) against a direct `read` (`ReadFile` on Windows) into the same buffer, for files of 4 KiB to 16 MiB, in MiB/s (median of 7 runs of 0.3 s), with a buffered and an unbuffered `std::filebuf`. The last lines give the worst cost and whether it is below 10% |

## Build

```sh
cd build
scons toolchain=gcc variant=release bench
scons toolchain=clang variant=release json_bench
```

- `bench` builds all benchmarks; the name of a benchmark (for example `json_bench`) builds only it.
- Use the release variant. It uses `-O2 -DNDEBUG` (MSVC: `/O2 /MD /DNDEBUG`).
- Libraries that a benchmark compares with are benchmark-only dependencies; the library and its
  tests do not use them.

## Results

Keep the latest result of a benchmark next to its binary, as `bin/<config>/bench/<name>.txt`:

```sh
../bin/gcc-release/bench/json_bench <inputs> > ../bin/gcc-release/bench/json_bench.txt
```

`bin/` is not under version control. Start each result file with a line in the style
`# GCC 14.2, -O2 -DNDEBUG, AMD Ryzen 7 5800H, WSL2, Boost 1.83, 2026-11-04` (compiler, flags, CPU,
OS, versions of the compared libraries, date). Compare results only from the same machine.

## MSVC

On Windows, in a "x64 Native Tools Command Prompt for VS 2022" (so that `cl.exe` is on `PATH`):

```bat
pip install scons
set BOOST_ROOT=C:\path\to\boost_1_86_0
cd build
scons toolchain=msvc variant=release bench
..\bin\msvc-release\bench\json_bench.exe <inputs> > ..\bin\msvc-release\bench\json_bench.txt
```

- Boost must be a full release (1.83 or later). Only headers are used, so no Boost build step is
  needed. `dep/boost` works instead of `BOOST_ROOT` (see `dep/README.md`).
- MSVC builds define `BOOST_ALL_NO_LIB`, because Boost's auto-linking would otherwise ask for
  compiled Boost libraries that are not used.
- `cmd.exe` does not expand wildcards such as `*.json`. Benchmarks link `setargv.obj` on MSVC, so
  the program expands wildcards in its arguments itself.
