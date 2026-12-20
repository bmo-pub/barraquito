# Run the benchmark

Use this guide to build the `benchmark` program and measure Barraquito and the third-party
libraries on your machine. For all options, see the [`benchmark` reference](../../reference/benchmark.md).
For what the results mean, see [Benchmarks](../../explanation/benchmarks.md).

## Get the data

1. From `build/`, get the third-party libraries and the Boost.JSON data:

   ```sh
   scons fetch --benchmark
   ```

   The command installs the Boost.JSON data into `build/dep/boost-json-data/`. It exits with
   status 1, because the benchmark data archive is not published yet.

2. Unpack the benchmark data archive into `build/dep/benchmark-data/` (the folder with its
   `README.md` and `*.bqd` samples), or set `BQ_BENCHMARK_DATA_ROOT` to the unpacked folder.
   Keep the folder name `benchmark-data`: it starts the stem names. Without the samples, the
   program measures only the Boost.JSON files.

The build compiles the paths of the two folders into the program.

## Build the program

From `build/`:

```sh
scons toolchain=gcc variant=release benchmark
```

The program is `bin/<build_name>/benchmark/benchmark` in the repository root, for example
`bin/gcc-release/benchmark/benchmark`. Use a `release` build: a `debug` build measures nothing
useful. For the other toolchains, see the [Build reference](../../reference/build.md).

To run the program on a machine without the build tools, add `crt=static`. Then copy the program,
`build/dep/boost-json-data/` and `build/dep/benchmark-data/` into one folder, and run the program
there with `--data=boost-json-data --data=benchmark-data`. The stem names are then the same as
on the build machine.

## Run the program

Run the program with no arguments for the full run:

```sh
../bin/gcc-release/benchmark/benchmark
```

- The first run converts the inputs into every Format, so the data folders must be writable.
- The result goes to `result-<host>.txt` in the current folder.
- Do not use the computer during the run.

For a shorter run, add `--quick`. To measure only some inputs, Formats or libraries, add a
filter, for example:

```sh
../bin/gcc-release/benchmark/benchmark --inputs='boost-json-data/*' --formats=json --libraries=rapidjson
```

`scons toolchain=gcc variant=release run_benchmark` builds the program and does the full run in
`build/`.

## Related

- [Compare two benchmark runs](compare-two-runs.md)
- [`benchmark` reference](../../reference/benchmark.md)
- [Benchmarks](../../explanation/benchmarks.md)
