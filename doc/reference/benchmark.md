# `benchmark`

`benchmark [OPTION]...`

The program that measures the load and save speed of Barraquito and the third-party libraries.
It reads its inputs from one data folder and writes one result file. The source is in
`src/benchmark/`. To run it, see [Run the benchmark](../how-to/benchmark/run-the-benchmark.md).
For the measured results, see [Benchmark results](benchmark-results.md). For what the results
mean, see [Benchmarks](../explanation/benchmarks.md).

## Options

| Option | Effect |
|---|---|
| `--data=DIR` | the data folder. Default: see [Data folder](#data-folder) |
| `--out=FILE` | the result file; `-` writes it to the standard output. Default: `result-<host>.txt` in the current folder. An existing file is overwritten |
| `--rounds=N` | timing rounds per row. Default: 5 |
| `--min-time=SECONDS` | the least time of one measurement. Default: 0.15 |
| `--warmup=SECONDS` | the warm-up time per row. Default: 0.1 |
| `--quick` | `--rounds=3 --min-time=0.05 --warmup=0.05`. An explicit timing option overrides its value |
| `--inputs=GLOBS` | only the inputs whose stems match, for example `base,boost-json/*`. The program converts only these inputs |
| `--formats=GLOBS` | only the rows of these Formats, for example `bqd,json+lz4` |
| `--libraries=GLOBS` | only the rows of these libraries, for example `bq,bq-arena,rapidjson`. A glob also matches a library with a thread suffix: `bq` selects `bqz:bq/1` and `bqz:bq/N` |
| `--no-load`, `--no-save` | no load rows, or no save rows. Both together are an error |
| `--diagnostics` | add the `bq-arena-reuse` rows. Works with all timing values |
| `--cpu=N` | pin the measuring thread to CPU N. Default: no pinning |
| `--threads=N` | the threads of the `bqz` `/N` rows, the calling thread included. Default: the logical CPUs, at most 8. With `--threads=1`, there are only `/1` rows |
| `--help` | print the usage and exit |

## Filters

GLOBS is a comma-separated list of patterns with `*` (any run of characters) and `?` (one
character). A pattern matches the whole name. Each pattern must match at least one name, else
the program stops with an error that lists the names that exist. The reference rows
(`bqd:bq-arena` for loads, `bqd:bq` for saves) always run.

## Data folder

The program uses the first data folder that it finds:

1. the folder that `--data=DIR` names;
2. `data/` next to the program;
3. `dep/benchmark-data/` of the source tree that built the program (its absolute path is
   compiled in).

The program scans the folder and its sub-folders. Sub-folders exist only for attribution and
management; all inputs are equal.

- **Input.** One stem: the file name without the Format extension, with its sub-folder. For
  example `mesh1` or `boost-json/canada`.
- **Source.** For each stem, the existing file of the highest priority: `bqd` > `bqz` >
  `msgpack` > `cbor` > `bson` > `json` > `xml`. The `.json.lz4` and `.msgpack.lz4` files are
  never sources.
- **Conversion.** At startup, before any timing, the program reads each source into a Document
  and writes every missing measured Format next to it as `<stem>.<ext>`, one file at a time. This
  includes `<stem>.json.lz4` and `<stem>.msgpack.lz4`. An existing file is used as it is. To make
  a file again, delete it. The first run on the full data folder writes about 2 GB.
- **Writable folder.** If the program must make a file and cannot, it stops with exit code 1.
- **Other files.** The program ignores `.md` and license files. It names other unknown files in
  one note line of the result file.

After the first run, every Format is in the folder, so the source of a stem is the bqd file that
an earlier run made. For example, `boost-json/canada.bqd` made from `canada.json`.

### Data archive

The benchmark data archive unpacks as `benchmark-data/`:

| Path | Content |
|---|---|
| `README.md` | the input rule |
| `*.bqd` | the 7 samples: real 3D asset Documents (`base`, `character-shape`, `graphics`, `mesh1`, `mesh2`, `regular.anim`, `texture-2582528830`) |
| `boost-json/` | the 14 benchmark files of Boost.JSON, unchanged (`canada`, `citm_catalog`, `twitter`, …; 15 MB), with `LICENSE_1_0.txt` and a `README.md` that names the source: Boost 1.92.0, `libs/json/bench/data/` |

Other third-party data goes into its own sub-folder, with its own license and attribution.

`python build/fetch.py --benchmark` copies the Boost.JSON files into
`dep/benchmark-data/boost-json/` from the Boost release. It does not overwrite existing files.
It does not get the samples.

## Formats and rows

A row name is `<format>:<row>`, for example `json:rapidjson` or `bqd:bq-arena`.

| Format | Barraquito rows | Third-party rows |
|---|---|---|
| `bqd` | `bq-arena`, `bq`, `bq-view` | |
| `bqz` | `bq/1`, `bq/N`, `bq-view/1`, `bq-view/N` | |
| `msgpack` | `bq-arena`, `bq` | `msgpack-cxx` |
| `cbor`, `bson` | `bq-arena`, `bq` | |
| `json` | `bq-arena`, `bq` | `boost.json`, `boost.json-arena`, `rapidjson`, `nlohmann` |
| `xml` | `bq-arena`, `bq` | `pugixml` |
| `json+lz4` | `bq` | `boost.json`, `boost.json-arena`, `rapidjson`, `nlohmann` |
| `msgpack+lz4` | `bq` | `msgpack-cxx` |

The `+lz4` Formats are the plain file in an LZ4 frame (level 1, 1 MiB blocks). The program
compresses and decompresses them with the linked lz4 library, in one thread. The `bqz` and `+lz4`
rows need lz4 in the build. A Format or library that is not in the build has no rows, and a note
line in the result file names it.

| Row | What one call does |
|---|---|
| `bq-arena` | `bq::<format>.read` into a `bq::pmr::doc` in a new `std::pmr::monotonic_buffer_resource` |
| `bq` | the read into a `bq::doc`; a save writes a `bq::doc` |
| `bq-view` | `bq::bqd.view`: a read-only Document View over the bytes, with no Payload copies. Over bqz: decode into one buffer, then the view over it |
| `bq/N`, `bq-view/N` | `bq::bqz.read` or `view` with N threads (a `bq::thread_pool` as the default Executor). N is 1 and the `--threads` value |
| `boost.json` | `boost::json::parse` (default storage); save: `serialize` |
| `boost.json-arena` | `parse` into a `monotonic_resource`; no save row |
| `rapidjson` | `Document::Parse` (default `MemoryPoolAllocator`); save: `Writer` into a `StringBuffer` |
| `nlohmann` | `json::parse`; save: `dump()` |
| `msgpack-cxx` | `msgpack::unpack` into an `object_handle` (a zone; `str` and `bin` copied into it); save: `pack` into an `sbuffer` |
| `pugixml` | `xml_document::load_buffer` (default flags); save: `save` with `format_raw` |
| `bq-arena-reuse` | only with `--diagnostics`: the `bq-arena` read into an arena over one buffer that stays allocated between calls |

- **A load row** times the parse only. The program reads the file into memory before timing. A
  load ends when the Document is in memory and every binary value is available as contiguous
  bytes. For the text Formats, the third-party rows decode each base64 value into a new byte
  vector with `bq::base_decode`.
- **A save row** writes to memory. A Barraquito row writes the Document loaded from the stem's
  source. A third-party row writes its own DOM, loaded once from its own Format's file. That DOM
  already holds the base64 text, so the third-party save rows do not encode base64.
- **A row that throws or reports an error** shows `failed`.

## Timing

- **Group.** The load rows of one input are one group, and its save rows are another. The first
  row of a group is its reference: `bqd:bq-arena` for loads, `bqd:bq` for saves.
- **Warm-up.** Before the rounds, each row of the group runs for the warm-up time.
- **Round.** One measurement of each row of the group, in turn. Each round reverses the row order
  of the round before.
- **Measurement.** The program calls the row until the minimum time has passed, and divides the
  time by the number of calls.

| Run | Rounds | Minimum per measurement | Warm-up per row | Typical time (21 inputs, 8 cores) |
|---|---|---|---|---|
| default | 5 | 0.15 s | 0.1 s | about 16 min |
| `--quick` | 3 | 0.05 s | 0.05 s | about 5 min |

## Result file

Progress goes to the standard error. The result file has `#` header lines, one column line, one
line per row, and a total time line.

The header lines give:

- the start time, the host, the CPU, the logical CPUs, the memory, the operating system, the
  power source (`AC`, `battery` or `unknown`) and the compiler;
- the library versions, the Formats, the timing values, the threads, the pinned CPU, the filters
  and `--diagnostics`;
- the data folder, the number of files made and the conversion time, and the source of each
  input;
- notes: Formats and libraries that are not in the build, failed conversions, ignored files and
  skipped inputs.

| Column | Value |
|---|---|
| `input` | the stem |
| `op` | `load` or `save` |
| `row` | the row name |
| `bytes` | the size of the stem's bqd file. All rows of a stem use the same size |
| `ns` | the median time of one call over the rounds |
| `spread` | `(max − min) / median` of the row's rounds |
| `rel_time` | the median over the rounds of `time of the row / time of the reference row` in the same round. Above 1, the row is slower than the reference |
| `MiB/s` | `bytes` divided by `ns` |

A row that failed shows `failed` in `ns` and `-` in the other measured columns. An input that
failed shows `# failed: <input>: <message>`.

## Exit codes

| Code | Meaning |
|---|---|
| 0 | the run finished and the result file is complete |
| 1 | no data folder, no input, a data folder that is not writable, or a result file that cannot be written |
| 2 | an option error |

## Related

- [Run the benchmark](../how-to/benchmark/run-the-benchmark.md)
- [Compare two benchmark runs](../how-to/benchmark/compare-two-runs.md)
- [Benchmark results](benchmark-results.md)
- [Benchmarks](../explanation/benchmarks.md)
- [Build reference](build.md): `crt=static` and the `benchmark` targets
