# `benchmark`

`benchmark [OPTION]...`

The program that measures the load and save speed of Barraquito and the third-party libraries.
It reads its inputs from one data folder and writes one result file. For the method and the
results, see [Benchmarks](../explanation/benchmarks.md). To run it, see
[Run the benchmark](../how-to/benchmark/run-the-benchmark.md).

## Options

| Option | Effect |
|---|---|
| `--data=DIR` | the data folder (see [Benchmarks: Data](../explanation/benchmarks.md#data)) |
| `--out=FILE` | the result file; `-` writes it to the standard output. Default: `result-<host>.txt` in the current folder |
| `--rounds=N` | timing rounds per row. Default: 5 |
| `--min-time=SECONDS` | the least time of one sample. Default: 0.15 |
| `--warmup=SECONDS` | the warm-up time per row. Default: 0.1 |
| `--quick` | `--rounds=3 --min-time=0.05 --warmup=0.05`. An explicit timing option overrides its value |
| `--inputs=GLOBS` | only the stems that match, for example `base,boost-json/*`. The program converts only these stems |
| `--formats=GLOBS` | only the rows of these Formats, for example `bqd,json+lz4` |
| `--libraries=GLOBS` | only the rows of these libraries, for example `bq,bq-arena,rapidjson`. A glob also matches a library with a thread suffix: `bq` selects `bqz:bq/1` and `bqz:bq/N` |
| `--no-load`, `--no-save` | no load rows, or no save rows. Both together are an error |
| `--diagnostics` | add the `bq-arena-reuse` rows. Works with all timing values |
| `--cpu=N` | pin the measuring thread to CPU N. Default: no pinning |
| `--threads=N` | the threads of the `bqz` `/N` rows. Default: the logical CPUs, at most 8 |
| `--help` | print the usage and exit |

## Filters

GLOBS is a comma-separated list of patterns with `*` (any run of characters) and `?` (one
character). A pattern matches the whole name. Each pattern must match at least one name, else
the program stops with an error that lists the names that exist. The reference rows
(`bqd:bq-arena` for loads, `bqd:bq` for saves) always run.

## Exit codes

| Code | Meaning |
|---|---|
| 0 | the run finished and the result file is complete |
| 1 | no data folder, no input, a data folder that is not writable, or a result file that cannot be written |
| 2 | an option error |
