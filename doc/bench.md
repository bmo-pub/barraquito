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
| `bqd_bench` | `src/bench/bqd_bench.cpp` | Save and load of Documents built in code, in three shape families (`large`: one or a few random binary Payloads of 1 KiB to 64 MiB; `small`: 1 and 7 Entries; `many`: 64 Ki and 147 Ki Entries, a 299 Ki-Entry tree and a 60-level chain), for every library Format that can represent them (bqd, JSON, CBOR, MessagePack, UBJSON, BSON; Native Profile, no limits) and a `memcpy` floor (the Payload bytes copied into new memory with no structure). External baselines, when their benchmark-only dependency is present (`dep/README.md`): `zpp_bits` and `flexbuf` save from the `bq::doc` and load into a `bq::doc` (FlexBuffers runs its `Verifier` first); `zpp_bits-view` and `flexbuf-view` load in place and read every Key and Payload size (bounds-checked); `flexbuf-trust` is the same view without the `Verifier`. The view rows share the save of the row above and report only a load. The bqd rows come first: `bqd` (save, then load into `bq::doc`), its `pmr` rows, `bqd-view` (a `doc_view` built over the saved bytes as a borrowed span, see [doc_view](doc_view.md)) and `bqd-view-doc` (the view, then converted into a `bq::doc`); the view rows share the save of `bqd`. The `pmr` rows (`bqd-`, `json-` and `cbor-` `pmr-new`, `pmr-mono`, `mux-pmr-mono`) also share the save of the Format row and load into a `bq::pmr::doc`: `pmr-new` with the default resource, `pmr-mono` with a new `monotonic_buffer_resource` per load (the Document is destroyed before the arena), and `mux-pmr-mono` the same through `bq::pmr::mux` (Settings with no limits). Each node is stored as Key bytes, Payload bytes and a child list, with no schema. Save writes to a new `back_inserter` buffer; load reads into a `bq::doc` and destroys it. Reports ns per Document (median of 3 runs of 0.1 s after 0.5 s of warm-up), ns per Entry, GiB/s of Payload and the ratio to the floor; checks each round trip once. Run it through `bqd_bench.py` (see [bqd_bench runs](#bqd_bench-runs)). New Formats and prototypes are rows in `make_rows` |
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
set BOOST_ROOT=C:\path\to\boost_1_86_0
cd build
scons toolchain=msvc variant=release bench
..\bin\msvc-release\bench\json_bench.exe <inputs> > ..\bin\msvc-release\bench\json_bench.txt
python ..\src\bench\bqd_bench.py ..\bin\msvc-release\bench\bqd_bench.exe --cpu=3 > ..\bin\msvc-release\bench\bqd_bench.txt
```

- Boost must be a full release (1.83 or later). Only headers are used, so no Boost build step is
  needed. `dep/boost` works instead of `BOOST_ROOT` (see `dep/README.md`).
- MSVC builds define `BOOST_ALL_NO_LIB`, because Boost's auto-linking would otherwise ask for
  compiled Boost libraries that are not used.
- `cmd.exe` does not expand wildcards such as `*.json`. Benchmarks link `setargv.obj` on MSVC, so
  the program expands wildcards in its arguments itself.
