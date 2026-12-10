# Benchmarks

Each `.cpp` file in `src/bench/` is one standalone benchmark program. The build makes one binary
per file, with the same name, in `bin/<config>/bench/`. Benchmarks are reports only: there are no
thresholds. Library code added for speed must not complicate the system much (for example the
bulk character runs of the JSON emitter).

| Benchmark | Source | Description |
|---|---|---|
| `json_bench` | `src/bench/json_bench.cpp` | [JSON speed report](json_bench.md), against Boost.JSON |
| `yaml_bench` | `src/bench/yaml_bench.cpp` | [YAML binary read report](yaml_bench.md), against `bq::json` |
| `cbor_bench` | `src/bench/cbor_bench.cpp` | Native CBOR write of each file of the JSON bench corpus (or of the files given as arguments), one Document per file, in MiB/s (median of 5 runs of 0.3 s), to three outputs: a `back_inserter` of `std::vector<std::byte>` (buffered), and sized `std::vector<std::byte>` and `std::vector<std::uint8_t>` (both one element at a time). A `back_inserter` of `std::vector<std::uint8_t>` is not an accepted output (ADR 0013) |
| `bqd_bench` | `src/bench/bqd_bench.cpp` | Save and load of Documents built in code, in three shape families (`large`: one or a few random binary Payloads of 1 KiB to 64 MiB; `small`: 1 and 7 Entries; `many`: 64 Ki and 147 Ki Entries, a 299 Ki-Entry tree and a 60-level chain), for every library Format that can represent them (bqd, JSON, CBOR, MessagePack, UBJSON, BSON; Native Profile, no limits) and a `memcpy` floor (the Payload bytes copied into new memory with no structure). External baselines, when their benchmark-only dependency is present (`dep/README.md`): `zpp_bits` and `flexbuf` save from the `bq::doc` and load into a `bq::doc` (FlexBuffers runs its `Verifier` first); `zpp_bits-view` and `flexbuf-view` load in place and read every Key and Payload size (bounds-checked); `flexbuf-trust` is the same view without the `Verifier`. The view rows share the save of the row above and report only a load. The bqd rows come first: `bqd` (save, then load into `bq::doc`), its `pmr` rows, `bqd-view` (a `doc_view` built over the saved bytes as a borrowed span, see [doc_view](doc_view.md)) and `bqd-view-doc` (the view, then converted into a `bq::doc`); the view rows share the save of `bqd`. The `pmr` rows (`bqd-`, `json-` and `cbor-` `pmr-new`, `pmr-mono`, `mux-pmr-mono`) also share the save of the Format row and load into a `bq::pmr::doc`: `pmr-new` with the default resource, `pmr-mono` with a new `monotonic_buffer_resource` per load (the Document is destroyed before the arena), and `mux-pmr-mono` the same through `bq::pmr::mux` (Settings with no limits). Each node is stored as Key bytes, Payload bytes and a child list, with no schema. Save writes to a new `back_inserter` buffer; load reads into a `bq::doc` and destroys it. Reports ns per Document (median of 3 runs of 0.1 s after 0.5 s of warm-up), ns per Entry, GiB/s of Payload and the ratio to the floor; checks each round trip once. Run it through `bqd_bench.py` (see [bqd_bench runs](#bqd_bench-runs)). New Formats and prototypes are rows in `make_rows` |
| `compress_bench` | `src/bench/compress_bench.cpp` | Corpus and baseline of the compressed Documents effort: generates synthetic bqd Documents (`--generate`) and times their loads into `bq::doc` and `doc_view`, from a buffer and from a path, and their bqd save; with bqz built, the same loads and a save in bqz at 1 and several threads (`--rows`, `--executor`), and `--check` of `lz4` CLI frames. Run it through `src/bench/compress_bench.py`, which adds the pinned `lz4` CLI baseline and the CLI checks ([compress_bench runs](#compress_bench-runs)) |
| `stream_buffer_bench` | `src/bench/stream_buffer_bench.cpp` | `std::filebuf::sgetn` into the thread-local stream buffer (ADR 0013) against a direct `read` (`ReadFile` on Windows) into the same buffer, for files of 4 KiB to 16 MiB, in MiB/s (median of 7 runs of 0.3 s), with a buffered and an unbuffered `std::filebuf`. The last lines give the worst cost and whether it is below 10% |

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

## bqd_bench runs

In one process, a row's result depends on the rows before it (allocator state), and parallel
processes compete for cores, cache and memory bandwidth. So run `bqd_bench` through
`src/bench/bqd_bench.py`. The script runs one process per row and shape, one process at a time,
3 rounds, and prints the median of the rounds with the spread between them (`(max - min) / median`):

```sh
python3 ../src/bench/bqd_bench.py ../bin/gcc-release/bench/bqd_bench --cpu=3 \
    > ../bin/gcc-release/bench/bqd_bench.txt
```

- Run time: about 15 minutes per compiler for the default run (10 shapes, 23 rows, 3 rounds; GCC
  and Clang), about 13 minutes for `--preset=large`.
  Do not run two benchmarks at the same time, also not one in WSL and one on the Windows host.
- `--preset=NAME` chooses shapes, rows and, for `large`, the sampling for one decision:

  | Preset | Shapes | Rows | Sampling |
  |---|---|---|---|
  | `default` | all except `blob-1MiB` and `blob-64MiB` | all | default |
  | `all` | all | all | default |
  | `small`, `many` | the family, without the extra shapes | all | default |
  | `large` | the family, without the extra shapes | all | 5 × 0.3 s |
  | `pmr-gate` | `wide-64Ki`, `records-16Ki`, `tree-8^6`, `chain-60` | `*pmr*` (gate of the pmr Document spec) | default |

  The `memcpy` row always runs, as the floor. `--shape`, `--format`, `--samples`, `--seconds` and
  `--warmup` override the preset (`--format` takes `fnmatch` patterns). `--repeat=N` sets the
  number of rounds, `--raw=FILE` keeps every single result, `--cpu=N` pins each process to one CPU
  (Linux and Windows). The script runs with the Python that SCons uses, also on Windows.
- `blob-1MiB` and `blob-64MiB` are extra shapes: they run only with `--shape=<name>`, `--shape=all`
  or `--preset=all`. `blob-64MiB` measures page faults on new memory (its `memcpy` floor costs 10×
  more per KiB than `blob-16MiB`), and `blob-1MiB` loads like `blobs-8x1MiB`.
- `bqd_bench` options: `--warmup=S` (untimed seconds before the samples of each save and load,
  default 0.5), `--samples=N` and `--seconds=S` (default 3 × 0.1 s), `--quick` (3 × 0.05 s, no
  warm-up; for smoke runs only), `--shape=name|family|all,…`, `--format=name,…`, `--no-floor` (skip
  timing the floor when the `memcpy` row is not chosen; the script uses it), `--trace` (the time of
  each sample, on standard error), `--list` (shapes and rows).
- Warm-up: with MSVC, loads that build a `bq::doc` are 10–50% slower during the first 0.3–0.4 s of
  a process (the Windows heap), and some saves up to 10%. glibc shows no warm-up. Without the
  warm-up, the MSVC many-Entry loads differ by up to 34% between sample settings.
- Precision with the default: on GCC, Clang and MSVC, about 90% of the many-Entry loads and small
  Documents differ by less than 5% between rounds. Rare single rounds differ by up to 30–60%
  (mostly Documents under 200 ns, view loads and the `memcpy` floor), and the median of 3 rounds
  hides them. Longer samples do not reduce this spread, except for large saves on MSVC
  (`blob-16MiB`: 19% median spread at 3 × 0.1 s, 4% at 5 × 0.3 s): use `--preset=large` for those.
  Builds differ by about ±10% from code placement alone, so do not read differences below a few
  percent between builds.

## compress_bench runs

`compress_bench.py` builds the corpus if a file is missing, then measures each file in its own
processes, 3 rounds, and prints the median:

```sh
python3 ../src/bench/compress_bench.py ../bin/gcc-release/bench/compress_bench --shape=all --cpu=3 \
    > ../bin/gcc-release/bench/compress_bench.txt
```

- **Corpus.** `compress_bench --generate=FOLDER [--shape=...]` writes one `<shape>.bqd` per shape,
  with default write options. The generator is deterministic: the same shape gives the same bytes.
  `compress_bench --list` prints the shapes; `scene-1GiB` is an extra shape (only with
  `--shape=all` or its name).

  | Shape | Content |
  |---|---|
  | `scene-4KiB` … `scene-1GiB` | mesh-like objects under `objects`: `mesh_NNNNNN` names, `u32` triangle indices near a walking base, RGBA8 gradient colors, `float` weights 99% zero, a 4×4 transform, small text attributes with repeated Keys |
  | `sparse90/99/999-16MiB` | `float` arrays with 90%, 99% or 99.9% zero elements, in 1 MiB Payloads |
  | `index-random-16MiB`, `index-local-16MiB` | `u32` in `[0, 1000000)`: uniform, or mesh-like (near a walking base) |
  | `color-16MiB`, `color-flat-16MiB` | RGBA8: gradients with noise of ±4, or a 16-color palette in runs of 1–64 |
  | `keys-1MiB`, `keys-16MiB` | many small Entries: similar names (`node_left_00042`), repeated Keys, short text Payloads |

- **Real samples.** Put real Documents as `dep/bqd-samples/*.bqd` (fetch-only, not committed).
  The script copies them into `<corpus>/samples/` and measures them after the synthetic shapes.
- **Corpus folder.** The default is `<temp>/barraquito-compress-corpus`, on a local file system.
  On a WSL2 drvfs mount (a Windows folder), opening a file costs about 1–3 ms, so path loads of
  small files are 100× slower there (`scene-4KiB`: 2.8 ms against 17 µs). Generating the
  default corpus takes about 10 s.
- **lz4 baseline.** Any `lz4` CLI (an upstream release binary or an OS package; the results below
  use v1.11.1), from `--lz4=PATH` or `BQ_LZ4_CLI` (dep/README.md). Without one, the script prints
  a note and skips the lz4 columns and CLI checks.
  Flags: `-1 -B7 -BI -T1` (level 1, 4 MiB independent blocks, content checksum, one thread). The
  defaults change to `-B5 -BD` in v1.12.0, so the flags are always explicit. Columns: the frame
  size; `comp`/`dec (mem)`, the in-memory speed of `lz4 -b1 -B7 -BI -T1 -i1` (fastest run,
  MB = 10^6 bytes); `cli comp`/`cli dec`, the wall time of the CLI from file to file (`dec` writes
  to the null device), with process start.
- **Loads.** `doc-buffer`: `bq::bqd.read` of the file bytes in memory; `doc-path`:
  `bq::mux.read(path, id::bqd)`; `view-buffer`: `bq::bqd.view` of the bytes; `view-path`:
  `bq::bqd.view(bq::mapped_file(path))`. No limits. The file is in the page cache.
  `bqd-save`: `bq::bqd.write` of the loaded `bq::doc` into a new `back_inserter` buffer (the bqd
  writer reserves the exact size; a sized `std::span` is about 8× slower on Payload-heavy Documents,
  because the generic sink copies byte by byte).
- **bqz rows** (only when bqz is built; `#if BQ_FORMAT_BQZ`). `compress_bench` writes the file as
  bqz with the default write options (LZ4 level 1, 1 MiB independent blocks, content size and
  checksum) to `<file>.bqz` beside it, checks that every bqz load below gives the bqd Document,
  then times:

  | Column | Call | Threads |
  |---|---|---|
  | `bqz-doc-buffer/T` | `bq::bqz.read` of the frame bytes in memory | 1, 4 |
  | `bqz-doc-path/T` | `bq::mux.read(path)` (detected by the `.bqz` extension, Settings `threads`) | 1, 4 |
  | `bqz-view-buffer/T` | `bq::bqz.view` of the frame bytes | 1, 8 |
  | `bqz-view-path/T` | `bq::bqz.view(bq::mapped_file(path))` | 1, 8 |
  | `bqz-save/T` | `bq::bqz.write` of the loaded `bq::doc` into a sized `std::span` | 1, 4 |

  No limits (`max_size = 0`). `--executor=pool` (default) installs a `bq::thread_pool()` (hardware
  count) as the process default; `--executor=none` installs nothing, so each parallel call starts
  and joins its own threads (inside the timed call). `--rows=bqd|bqz|all` (default `all`) chooses
  the rows of one process.
- **Processes and pinning.** The script runs `--rows=bqd` pinned to `--cpu`, and `--rows=bqz`
  pinned to `--bqz-cpus` (a comma list; give several CPUs, else the threads share one core). The
  thread probe uses the 8 physical cores: `--bqz-cpus=0,2,4,6,8,10,12,14`. `--no-bqz` skips the
  bqz rows, `--executor` is passed on.
- **bqz table.** After the bqd table: `bqz bytes`; `vs lz4`, the size against the `lz4 -1 -B7 -BI`
  frame in % (bqz writes 1 MiB blocks and a content size); the loads in GB/s of bqd bytes; the
  saves in µs; `target`, `bqz-save/1` divided by `bqd-save` plus the `lz4 -b1` in-memory
  compression time (the soft target is at most about 2); `cli`, the checks below. The totals add
  the bytes and the times of the real samples, of the synthetic shapes and of all files.
- **CLI checks** (`cli` column, `ok` or `FAIL:<names>`): `lz4 -d` of `<file>.bqz` equals the bqd
  file (`lz4-d`); the file compressed by the CLI with its default flags (`default`: 4 MiB
  independent blocks, content checksum, no content size) and with `-BD` (`BD`: linked blocks)
  loads with `compress_bench --check=FRAME FILE.bqd`, which runs every bqz load above on the frame
  and compares the result with the bqd Document.

### bqz results

GCC 14.2.0 and Clang 19.1.7 (libstdc++), `-O2 -DNDEBUG`, AMD Ryzen 7 5800H, WSL2, 2026-12-08,
default shapes plus the 9 real samples (193 MB), `--cpu=3 --bqz-cpus=0,2,4,6,8,10,12,14`,
`--executor=pool`, 3 rounds (about 17 minutes per compiler). Real samples total, GB/s of bqd bytes
(GCC / Clang), against the soft targets of the bqz spec:

| Row | Result | Soft target |
|---|---|---|
| `bqz-doc-buffer/1` | 2.84 / 2.85 | about 2.8 |
| `bqz-doc-buffer/4` | 3.38 / 3.37 | 3.4–3.75 |
| `bqz-doc-path/1`, `/4` | 2.76 / 2.77, 3.34 / 3.29 | |
| `bqz-view-buffer/1` | 1.98 / 1.99 | about 2.5 |
| `bqz-view-buffer/8` | 6.70 / 6.74 | about 12 |
| size against `lz4 -1 -B7 -BI` | +0.09% (per file −0.17% to +0.65%, `texture` +0.65%) | within 0.1% |
| `bqz-save/1` against `bqd-save` + lz4 level 1 | 0.50 / 0.47 (per file at most 1.07, except `scene-4KiB` 4.4 and `scene-64KiB` 1.5) | at most about 2 |
| `bqz-save/4` | 97 ms / 93 ms for 193 MB (`save/1`: 254 / 237 ms) | |

- The view rows time the whole call, including freeing the decoded buffer (as every load row
  destroys its result). The thread probe, where the view targets come from, freed it outside the
  clock. Without the free, the same view calls give the probe's numbers (`mesh1` 1.79 and 10.4 GB/s,
  `shape1` 2.30 and 12.9, `texture` 1.85 and 10.3, at 1 and 8 threads). So the view gap is the
  measurement, not the decode.
- `--executor=none` (GCC, samples only, `bin/gcc-release/bench/compress_bench-none.txt`): read
  2.76 and 3.14 GB/s, view 1.98 and 6.62, `bqz-save/4` 97 ms: within a few percent of the pool,
  except read at 4 threads (−7%).
- Small Documents: one bqz save allocates a block buffer and an LZ4 state (about 2 MiB), so
  `scene-4KiB` saves in 31 µs against 4 µs for bqd.
- `bqz-doc-buffer/1` is faster than bqd `doc-buffer` on the many-Entry shapes (`keys-1MiB`:
  6.2 ms against 8.4 ms) and on `scene-16MiB`; not examined.

MSVC (VS 2022 Build Tools 14.44, `/O2 /MD /DNDEBUG`), same machine, Windows host, 2026-12-09,
same corpus and lz4 1.11.1 CLI (built from `dep/lz4/build/VS2022`), the whole run pinned to the 8
physical cores (`ProcessorAffinity = 0x5555` on the shell; the script pins only on Linux), 3 rounds
(about 17 minutes per run). Real samples total, GB/s of bqd bytes, `--executor=pool` /
`--executor=none` (`bin/msvc-release/bench/compress_bench.txt`, `compress_bench-none.txt`):

| Row | MSVC pool / none | GCC pool | Soft target |
|---|---|---|---|
| `bqz-doc-buffer/1` | 2.71 / 2.70 | 2.84 | about 2.8 |
| `bqz-doc-buffer/4` | 3.44 / 3.70 | 3.38 | 3.4–3.75 |
| `bqz-doc-path/1`, `/4` | 1.98, 3.04 / 1.98, 3.08 | 2.76, 3.34 | |
| `bqz-view-buffer/1` | 3.17 / 3.18 | 1.98 | about 2.5 |
| `bqz-view-buffer/8` | 4.35 / 4.29 | 6.70 | about 12 |
| size against `lz4 -1 -B7 -BI` | +0.09% | +0.09% | within 0.1% |
| `bqz-save/1` against `bqd-save` + lz4 level 1 | 0.90 / 0.90 (`scene-4KiB` 2.4) | 0.50 | at most about 2 |
| `bqz-save/4` | 99 ms / 101 ms for 193 MB (`save/1`: 254 ms) | 97 ms | |

- `cli` is `ok` for all 23 files in both runs.
- Read at 1 thread is 5% under GCC and the target; at 4 threads it meets the target.
- Path loads are 10–30% slower than on Linux, as for plain bqd (`bqd` `doc-path` is about 2× its
  `doc-buffer` on the large samples): mapping and faulting the file costs more on Windows.
- View at 8 threads stops at about 4.3–4.6 GB/s on every file of 16 MiB or more, against 10–17
  GB/s for the same decode in the Windows thread probe, which freed the buffer outside the clock.
  As on Linux the row includes freeing the decoded buffer (and its fresh pages); on Windows this
  costs more. Not examined further. View at 1 thread is faster than on Linux.
- `bqd-save` is about 4× faster than with GCC (61 against 267 ms), so the save ratio is higher;
  `bqz-save` itself takes the same time on both.
- `--executor=none` is within 2% of the pool, except read at 4 threads (+8%, within the noise of
  one run): the 61–273 µs thread start per call is small against loads of milliseconds.

### Executor wake cost

The thread probe's `--launch` mode (a bqz-effort prototype, the
`bqpool` supplier: `bq::thread_pool` of 16 threads behind `bq::detail::parallel_call`), GCC 14.2,
pinned to the 8 physical cores, µs per call to start N helpers and wait for them:

| N | probe pool, back to back | `thread_pool` with a condition variable | `thread_pool` with one wake word per worker | probe pool, 2 ms idle | condition variable | wake word |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 4.7 | 51 | 30 | 94 | 113 | 98 |
| 2 | 47 | 192 | 30 | 105 | 309 | 74 |
| 4 | 91 | 191 | 59 | 146 | 310 | 91 |
| 8 | 151 | 197 | 117 | 227 | 310 | 171 |
| 16 | 268 | 198 | 220 | 394 | 309 | 335 |

The condition variable (`notify_all` wakes all 16 workers) was 100–200 µs slower per call than the
probe pool at N = 2–4 (45–85 µs at N = 6–8), above the spec's 50 µs limit, so `thread_pool` now uses one `std::atomic::wait` word per
worker and wakes only as many idle workers as calls.

MSVC (VS 2022 Build Tools 14.44, `/O2 /MD`), same machine, Windows host, 2026-12-09, same probe and
pinning (affinity `0x5555`), one run, wake-word `thread_pool` (`results-msvc-thread-pool.txt`):

| N | per-call threads, back to back | probe pool | `thread_pool` | per-call threads, 2 ms idle | probe pool | `thread_pool` |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 61 | 0.3 | 0.7 | 284 | 75 | 79 |
| 2 | 91 | 0.4 | 1.1 | 377 | 32 | 21 |
| 4 | 171 | 2.4 | 4.5 | 614 | 104 | 28 |
| 8 | 273 | 16 | 5.9 | 825 | 99 | 33 |
| 16 | 544 | 22 | 19 | 1084 | 59 | 30 |

`thread_pool` is at most 2 µs slower than the probe pool back to back and at most 4 µs slower after
idle (faster at most N), well inside the 50 µs limit. Back to back, both pools wake in about 1 µs
(MSVC's `atomic::wait` spins before it sleeps); after 2 ms idle the pool rows are noisy (one run).
Per-call threads cost 61–273 µs at N = 1–8, about 4–6× more after idle.

### pmr gate: the destructor skip

The gate of the pmr Document spec compares two builds of `bqd_bench`: one with the destructor skip
of `ordered_multimap` (see [ordered_multimap](ordered_multimap.md)) and one without it. It passes
on a compiler when the `pmr-mono` loads are at least 10% faster with the skip (geometric mean of
the four shapes) and the `pmr-new` loads stay within about 10%. Do not tune the code with
`noinline` or `cold` to pass it.

Build the binary without the skip with a temporary edit, keep a copy, and undo the edit:

1. In `src/root/bq/ordered_multimap.hpp`, `~table()`, replace
   `if constexpr (releases_elements<Key, Mapped, Allocator, OrderContainer, table>())` with
   `if constexpr (false)`.
2. `scons toolchain=gcc variant=release bqd_bench`, then copy `bqd_bench` to `bqd_bench-noskip`.
3. Undo the edit and build again.
4. Run `bqd_bench.py` with `--preset=pmr-gate --cpu=3` on each binary, one after the other.

Results, GCC 14.2.0 and Clang 19.1.7 (libstdc++), `-O2 -DNDEBUG`, AMD Ryzen 7 5800H, WSL2,
2026-12-04, `--preset=pmr-gate --cpu=3` (86 s per run). Load change with the skip (negative is
faster), per shape and as the geometric mean:

| Compiler | Row | chain-60 | wide-64Ki | records-16Ki | tree-8^6 | Mean | Gate |
|---|---|---|---|---|---|---|---|
| GCC | `cbor-pmr-mono` | -5.8% | -10.6% | -11.5% | -16.6% | **-11.2%** | pass |
| GCC | `cbor-mux-pmr-mono` | -8.6% | -10.7% | -11.0% | -16.7% | -11.8% | |
| GCC | `cbor-pmr-new` | +2.3% | -5.6% | -3.6% | -1.2% | -2.1% | pass |
| GCC | `json-pmr-mono` | -5.4% | -7.6% | -13.3% | -13.5% | **-10.0%** | pass (at the limit) |
| GCC | `json-mux-pmr-mono` | -5.1% | -7.4% | -14.5% | -14.5% | -10.5% | |
| GCC | `json-pmr-new` | +1.3% | +2.9% | +4.0% | +1.1% | +2.3% | pass |
| Clang | `cbor-pmr-mono` | -2.1% | -5.6% | -8.1% | -13.1% | **-7.3%** | **miss** |
| Clang | `cbor-mux-pmr-mono` | -3.9% | -6.6% | -8.5% | -12.4% | -7.9% | |
| Clang | `cbor-pmr-new` | +4.3% | +2.5% | -0.9% | +0.1% | +1.5% | pass |
| Clang | `json-pmr-mono` | -7.1% | -7.1% | -14.3% | -13.1% | **-10.5%** | pass |
| Clang | `json-mux-pmr-mono` | -7.8% | -7.4% | -15.6% | -13.0% | -11.0% | |
| Clang | `json-pmr-new` | +1.6% | +3.6% | -1.7% | -0.7% | +0.7% | pass |

A second Clang pair gave `cbor-pmr-mono` -8.8%, `cbor-mux-pmr-mono` -8.4%, `json-pmr-mono` -10.6%,
`cbor-pmr-new` +1.4% and `json-pmr-new` -0.3%: the CBOR miss is not noise. The skip gains most on
the deep and record shapes (`tree-8^6`, `records-16Ki`) and least on `chain-60` and `wide-64Ki`.

Load times with the skip (GCC, ns per Document): `cbor-pmr-new` / `cbor-pmr-mono`: `chain-60`
15 512 / 8 862, `wide-64Ki` 4 352 126 / 4 558 482, `records-16Ki` 15 919 128 / 15 456 500,
`tree-8^6` 37 247 266 / 29 685 374. JSON: `records-16Ki` 17 313 449 / 9 776 473. With CBOR, the
arena gains almost nothing on `records-16Ki`, and on `wide-64Ki` the arena is slower than the
default resource with both Formats.

MSVC (VS 2022), `/O2 /MD /DNDEBUG`, same machine, Windows host, 2026-12-05,
`--preset=pmr-gate --cpu=3` (spread between rounds at most 6.4%):

| Compiler | Row | chain-60 | wide-64Ki | records-16Ki | tree-8^6 | Mean | Gate |
|---|---|---|---|---|---|---|---|
| MSVC | `cbor-pmr-mono` | -2.3% | -4.9% | -9.0% | -10.5% | **-6.7%** | **miss** |
| MSVC | `cbor-mux-pmr-mono` | -4.6% | -4.1% | -8.7% | -10.5% | -7.0% | |
| MSVC | `cbor-pmr-new` | +3.9% | +1.5% | +0.3% | +1.9% | +1.9% | pass |
| MSVC | `json-pmr-mono` | -3.5% | -4.8% | -10.0% | -11.5% | **-7.5%** | **miss** |
| MSVC | `json-mux-pmr-mono` | -4.0% | -5.0% | -11.5% | -11.6% | -8.1% | |
| MSVC | `json-pmr-new` | +1.0% | +2.4% | +2.8% | +1.6% | +2.0% | pass |

As on GCC and Clang, the skip gains about 10% on `records-16Ki` and `tree-8^6`, but only 2–5% on
`chain-60` and `wide-64Ki`, so the mean stays below 10%. `pmr-new` is not affected.

Decision (2026-12-05): the results are accepted as they are. The gate passes on GCC and misses on
Clang (CBOR) and MSVC (CBOR and JSON), but the skip makes arena loads 7–11% faster with every
compiler and costs nothing on `pmr-new`.

To repeat the MSVC run on the Windows host, in a "x64 Native Tools Command Prompt for VS 2022":

```bat
cd build
scons toolchain=msvc variant=release bqd_bench
copy ..\bin\msvc-release\bench\bqd_bench.exe ..\bin\msvc-release\bench\bqd_bench-skip.exe
rem Temporary edit (step 1 above), then:
scons toolchain=msvc variant=release bqd_bench
copy ..\bin\msvc-release\bench\bqd_bench.exe ..\bin\msvc-release\bench\bqd_bench-noskip.exe
rem Undo the edit, then:
scons toolchain=msvc variant=release bqd_bench
python ..\src\bench\bqd_bench.py ..\bin\msvc-release\bench\bqd_bench-skip.exe --preset=pmr-gate --cpu=3 > ..\bin\msvc-release\bench\pmr-gate.txt
python ..\src\bench\bqd_bench.py ..\bin\msvc-release\bench\bqd_bench-noskip.exe --preset=pmr-gate --cpu=3 > ..\bin\msvc-release\bench\pmr-gate-noskip.txt
```

Close other programs and do not run a benchmark in WSL at the same time.

### bqd results

GCC 14.2.0 and Clang 19.1.7 (libstdc++), `-O2 -DNDEBUG`, AMD Ryzen 7 5800H, WSL2, 2026-12-05,
`bqd_bench.py --cpu=3` (default preset, 894 s) and `--preset=large --cpu=3` (786 s). The spec's
targets are soft: a miss is reported, not fixed by restructuring the code. GCC / Clang:

| Target | Shapes | Result | |
|---|---|---|---|
| Large loads at the `memcpy` floor | `blob-64KiB`, `blobs-8x1MiB` | 1.0–1.1× / 1.0–1.1× | hit |
| | `blob-16MiB` | 3.8× / 4.1× | **miss** |
| File saves of large Payloads at 1.05–1.3× the floor | `blob-64KiB`, `blob-16MiB`, `blobs-8x1MiB` | file saves not measured; byte-container saves 1.0× / 1.0–1.1× | not measured |
| Many-Entry loads within `cnt32ap` + 4–29% | `wide-64Ki`, `records-16Ki`, `tree-8^6`, `chain-60` | default: +110/+129/+19/+22% / +109/+114/+15/+15%; with `GLIBC_TUNABLES` (heap note): +6/+19/+21/+20% / +13/+24/+13/+15% | hit only with `GLIBC_TUNABLES` |
| Small loads 3–5× faster than `ubjson` | `tiny` | 2.1× / 1.9× (104 / 121 ns) | **miss** |
| | `small` | 4.1× / 3.9× (378 / 429 ns) | hit |
| View builds at 7–15 ns per Entry | `wide-64Ki`, `records-16Ki`, `tree-8^6` | 11.0–13.5 / 11.4–14.5 | hit |
| | `chain-60` | 26.4 / 32.8 | **miss** |
| View builds within `v-cnt32ap` + 4–29% | `wide-64Ki` | −13% / +5% | hit |
| | `records-16Ki`, `tree-8^6`, `chain-60` | +66–71% / +101–130% | **miss** |

- References: `cnt32ap` and `v-cnt32ap` from the forms probe (bqd-format effort,
  `prototype/forms-probe/results-gcc14.txt` and `-clang19.txt`), same machine, older builds.
- **Heap note.** `bqd_bench.py` starts a new process per row and shape, so a many-Entry load
  frees a few MiB of heap and glibc gives it back to the system (`trim_threshold`, 128 KiB by
  default); the next load page-faults it in again. The probes ran every shape in one process, after
  the large blobs had raised the threshold. Many-Entry `bqd` loads in the default run:
  `wide-64Ki` 91 / 98, `records-16Ki` 121 / 123, `tree-8^6` 120 / 127, `chain-60` 69 / 77 ns per
  Entry; CBOR and UBJSON pay the same. With
  `GLIBC_TUNABLES=glibc.malloc.trim_threshold=4294967296:glibc.malloc.mmap_threshold=33554432`
  `wide-64Ki` drops to 46 / 53 and `records-16Ki` to 63 / 72 ns per Entry; `tree-8^6`,
  `chain-60` and the views do not change. The many-Entry row of the table shows both runs.
  `bqd-pmr-mono` (one arena per load) is not affected: 57 / 58 and 75 / 73 ns per Entry.
- `blob-16MiB` loads are 3.7–4.2× the floor in every Format that loads into a `bq::doc` or
  `bq::pmr::doc` (CBOR, UBJSON and `zpp_bits` too), and were 2.4× in the first benchmark. bqd
  allocates the Payload once and copies it with one `memcpy`. A standalone loop of the same
  allocation (`operator new` with 64-byte alignment) and `flexarray::assign_range` runs at the
  floor, and the load causes about 50 page faults per call, not one per page; the cause is not
  found.
- `tiny`: one Entry; the fixed cost of a read (options, result, `std::expected`) dominates.
  `zpp_bits` loads it in 80 ns.
- Views: `chain-60` pays the fixed cost of a view (state block and arena, about 120 ns, see
  `tiny`) over 60 Entries. On `records-16Ki` and `tree-8^6` the bounds checks (about +10%), the
  48-byte Entries and the lead-byte dispatch cost more than in the probe stand-in. Counted levels
  are built in place in the arena (no scratch stack), so there is no obvious mistake.
- File saves are not measured: `bqd_bench` has no file-save row. The saves above write to a
  `back_inserter` of a byte container (counting pass, exact `reserve`). File saves of large
  Payloads go through the 64 KiB stream Sink with the bypass (see [bqd](bqd.md)).
- `bqd-view-doc` (view, then `bq::doc(view)`) costs 1.04–1.13× a direct `bqd` load on
  `wide-64Ki`, `records-16Ki` and `tree-8^6`, 1.6× on `chain-60` and 1.0× on large blobs.
- `bqd-pmr-mono` loads `tree-8^6` in 0.51–0.56× and `records-16Ki` in 0.60–0.62× the time of `bqd`.
  The spec's `bqd-pmr` row (load into `bq::pmr::doc` with a monotonic arena) is `bqd-pmr-mono`.

MSVC: pending a run by a human on the Windows host (the container has no Windows host access).
To run it:

```bat
cd build
scons toolchain=msvc variant=release bqd_bench
python ..\src\bench\bqd_bench.py ..\bin\msvc-release\bench\bqd_bench.exe --cpu=3 > ..\bin\msvc-release\bench\bqd_bench.txt
python ..\src\bench\bqd_bench.py ..\bin\msvc-release\bench\bqd_bench.exe --preset=large --cpu=3 > ..\bin\msvc-release\bench\bqd_bench-large.txt
```

## MSVC

On Windows, in a "x64 Native Tools Command Prompt for VS 2022" (so that `cl.exe` is on `PATH`):

```bat
pip install scons
python build\fetch.py --bench
cd build
scons toolchain=msvc variant=release bench
..\bin\msvc-release\bench\json_bench.exe <inputs> > ..\bin\msvc-release\bench\json_bench.txt
python ..\src\bench\bqd_bench.py ..\bin\msvc-release\bench\bqd_bench.exe --cpu=3 > ..\bin\msvc-release\bench\bqd_bench.txt
```

- `build/fetch.py` puts Boost in `dep/boost`; `BQ_BOOST_ROOT` names another Boost (1.83 or later;
  see `dep/README.md`). SCons compiles Boost.ProgramOptions from its sources, so there is no Boost
  build step.
- MSVC builds define `BOOST_ALL_NO_LIB`, because Boost's auto-linking would otherwise ask for
  compiled Boost libraries that are not used.
- `cmd.exe` does not expand wildcards such as `*.json`. Benchmarks link `setargv.obj` on MSVC, so
  the program expands wildcards in its arguments itself.
