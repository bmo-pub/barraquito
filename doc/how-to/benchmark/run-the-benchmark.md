# Run the benchmark

Use this guide to build the `benchmark` program and measure Barraquito and the third-party
libraries on your machine. For all options, see the [`benchmark` reference](../../reference/benchmark.md).
For what the results mean, see [Benchmarks](../../explanation/benchmarks.md).

## Get the data

1. Get the third-party libraries, and copy the Boost.JSON data into
   `dep/benchmark-data/boost-json/`:

   ```sh
   python build/fetch.py --benchmark
   ```

2. Unpack the benchmark data archive, and copy its `*.bqd` samples into `dep/benchmark-data/`.
   `fetch.py` does not get the samples. Without them, the program measures only the Boost.JSON
   files.

## Build the program

From `build/`:

```sh
scons toolchain=gcc variant=release benchmark
```

The program is `bin/<config>/benchmark/benchmark` in the repository root, for example
`bin/gcc-release/benchmark/benchmark`. Use a `release` build: a `debug` build measures nothing
useful. For the other toolchains, see the [Build reference](../../reference/build.md).

To run the program on a machine without the build tools, add `crt=static`. Then put the program
into a folder, with the unpacked `benchmark-data/` next to it as `data/`.

## Run the program

Run the program with no arguments for the full run:

```sh
../bin/gcc-release/benchmark/benchmark
```

- The first run converts the samples into every Format, so the data folder must be writable.
- The result goes to `result-<host>.txt` in the current folder.
- Do not use the computer during the run.

For a shorter run, add `--quick`. To measure only some inputs, Formats or libraries, add a
filter, for example:

```sh
../bin/gcc-release/benchmark/benchmark --inputs='boost-json/*' --formats=json --libraries=rapidjson
```

`scons toolchain=gcc variant=release run_benchmark` builds the program and does the full run in
`build/`.

## Related

- [Compare two benchmark runs](compare-two-runs.md)
- [`benchmark` reference](../../reference/benchmark.md)
- [Benchmarks](../../explanation/benchmarks.md)
