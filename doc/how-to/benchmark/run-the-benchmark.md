# Run the benchmark

Use this guide to measure Barraquito and the third-party libraries on your machine with the
`benchmark` program. For the meaning of the rows and the results, see
[Benchmarks](../../explanation/benchmarks.md). For all options, see the
[`benchmark` reference](../../reference/benchmark.md).

## Run it from a build

1. Get the baselines and the Boost.JSON data, and put our samples from the benchmark data
   archive into `dep/benchmark-data/`:

   ```sh
   python build/fetch.py --benchmark
   ```

2. Build and run the default (full) run, about 16 min:

   ```sh
   cd build
   scons toolchain=gcc variant=release run_benchmark
   ```

   SCons runs the program in `build/`, so the result is `build/result-<host>.txt`.

3. To give options, build only the program and start it yourself:

   ```sh
   scons toolchain=gcc variant=release benchmark
   ../bin/gcc-release/benchmark/benchmark --quick --cpu=3
   ../bin/gcc-release/benchmark/benchmark --inputs='boost-json/*' --formats=json --libraries=rapidjson
   ```

## Run it on another machine

A static binary and the data folder run on a machine with no compiler, no Python and no admin
rights.

1. Build a binary with a static C and C++ runtime:

   ```sh
   # Linux: a fully static binary runs on any distribution
   scons toolchain=gcc variant=release crt=static benchmark
   # Windows, "x64 Native Tools Command Prompt for VS 2022": needs no VC++ Redistributable
   scons toolchain=msvc variant=release crt=static benchmark
   ```

   The binary is `bin/<config>-static-crt/benchmark/benchmark` (`benchmark.exe` on Windows).
2. Put the binary into a folder, and the unpacked `benchmark-data/` next to it as `data/`. The
   folder must be writable, because the first run converts the samples.
3. Plug in the computer and close other programs (see [Make a laptop run steady](#make-a-laptop-run-steady)).
4. Run `benchmark` with no arguments, or `benchmark --quick` for a shorter run. Do not use the
   computer during the run.
5. Send `result-<host>.txt`.

## Make a laptop run steady

Laptops change their clock speed with temperature and power. Interleaved rounds cancel slow
drift, but these steps make a run steadier:

1. Plug in the power cable. On Windows, set the power mode to "Best performance".
2. For the steadiest ratios, turn off the boost clock for the run:

   ```bat
   powercfg /setacvalueindex SCHEME_CURRENT SUB_PROCESSOR PERFBOOSTMODE 0
   powercfg /setactive SCHEME_CURRENT
   ```

3. Run `wsl --shutdown` before a Windows run. Do not run two benchmarks at the same time (also
   not one in WSL and one on Windows).
4. After the run, turn the boost clock on again: `PERFBOOSTMODE 2` (the default on most
   machines), then `/setactive` again.
5. Run twice, on different days. Keep a result when the two runs agree within their spread.

## Related

- [Benchmarks](../../explanation/benchmarks.md)
- [`benchmark` reference](../../reference/benchmark.md)
- [Build reference](../../reference/build.md): `crt=static` and the `benchmark` targets
