# Benchmarks

This page explains how fast Barraquito reads and writes data next to well-known third-party
libraries, and why. Use it to decide whether Barraquito fits your speed needs, and which Format
and Document type to use. The full tables are in [Benchmark results](../reference/benchmark-results.md).

## What the benchmark measures

One program, `benchmark`, loads and saves the same data with Barraquito and with Boost.JSON,
RapidJSON, nlohmann/json, msgpack-cxx and pugixml. It uses two kinds of input:

- **Samples**: 7 real 3D asset Documents (meshes, a texture, an animation), from 4 MB to 123 MB
  in bqd. Most of their bytes are large binary Payloads.
- **Parser files**: the 14 benchmark files of Boost.JSON (15 MB): typical JSON with many small
  values and no binary data.

Each measurement is a **row**, named `<format>:<library>`, for example `json:rapidjson`. The
Barraquito rows are:

- `bq-arena`: a read into a `bq::pmr::doc` in a `std::pmr::monotonic_buffer_resource` (an arena);
- `bq`: a read into the default `bq::doc`;
- `bq-view`: a read-only `bq::doc_view` over bqd bytes, with no Payload copies;
- `bq/1`, `bq/8`: bqz with 1 or 8 threads.

The [`benchmark` reference](../reference/benchmark.md#formats-and-rows) defines every row.

The benchmark answers these questions:

1. Are bqd and the in-memory Document at least as fast as the fastest libraries for the fastest
   Formats (MessagePack, BSON)?
2. Are they substantially faster than JSON and XML?
3. How much slower and smaller is bqz than bqd? And than compressed JSON or MessagePack?
4. Are Barraquito's readers and writers for third-party Formats not substantially slower than the
   most popular native libraries, on the samples?
5. How much slower are they than the fastest libraries on the parser files?

## How to read the numbers

All numbers on this page are **time ratios**: "A takes 2× the time of B" means that A is half as
fast. The ranges are over the three compilers (GCC 14, Clang 19, MSVC 19.44) of one machine, an
8-core laptop. Each value is a geometric mean over the samples or over the parser files. The
results page gives the range per input.

### How much to trust a number

Two runs on different days differ by a median of 3.7% per parser row, and by up to about 11%
for 9 of 10 rows. Do not read smaller differences.

The sample rows move more. The time of a large-Payload load depends on the state of the heap and
of the memory mappings that the earlier rows leave (see [Fresh memory](#fresh-memory)). All
ratios of one sample can move together by up to 3× between runs. Compare the samples by their
means, and run twice before you trust one sample.

The results come from runs with 5 rounds of at least 0.3 s per row. The current default is 0.15
s, because longer timing does not make the results more accurate: a `--quick` run (0.05 s)
differs from a 0.3 s run in the same session by only 1.6%. The noise comes from the machine and
the heap, which no timing value removes. The default keeps 5 rounds, so that the median still
holds when two rounds are bad. Windows runs have more bad rounds.

## Answers

### 1. Binary Formats: bqd ties on full loads, and the view is much faster

- MessagePack, CBOR and BSON load the samples in 0.79–1.34× the time of bqd, with Barraquito's
  readers and with msgpack-cxx.
- A `bq::doc_view` over bqd is ready in 0.0016–0.0025× the time of a bqd load (0.14 µs to 0.1
  ms), because it copies no Payload. Its time depends on the number of Entries, not on the bytes.
- A bqd save is the fastest save. msgpack-cxx takes 1.05–1.55× its time; Barraquito's
  MessagePack, CBOR and BSON writers take 3.0–3.5×.

A full load of the samples is mostly the copy of large binary Payloads, and every binary Format
copies them once. So the Formats tie. bqd's lead is the view, the alignment of the arrays for
typed access (see [Payload and alignment](payload-and-alignment.md)), and a Document that can
change.

### 2. Text Formats: bqd is an order of magnitude faster

On the samples, relative to a bqd load:

| Load | Time |
|---|---|
| JSON with Boost.JSON, the fastest JSON parser here | 9.1–16.3× |
| JSON with RapidJSON | 27–50× |
| JSON with nlohmann/json | 64–104× |
| XML with pugixml | 11.3–21.5× |

Per sample, Boost.JSON takes 5–39× the time of bqd. Saves differ less: a JSON save with
Boost.JSON takes 7.2–10.6× the time of a bqd save, and an XML save with pugixml 5.3–8.8×. A text
Format must encode every binary value as base64 text and parse it back. bqd stores the bytes as
they are.

### 3. bqz: twice the load time of bqd, 58% of the size

- **Size.** bqz holds the 279 MB of bqd in 163 MB (0.58×). MessagePack in an LZ4 frame of the
  same level has the same size. JSON in LZ4 takes 222 MB (bqz is 25–37% smaller per sample), and
  plain JSON 372 MB.
- **Load.** One thread loads bqz in 1.95–2.57× the time of bqd; 8 threads in 1.30–1.62×. A view
  over bqz with 8 threads is ready in 0.77–0.98× the time of a bqd load.
- **Load against other compressed data.** Relative to a one-thread bqz load, LZ4 plus msgpack-cxx
  takes 1.4–2.1× the time, plain JSON with Boost.JSON 4.7–6.3×, and LZ4 plus Boost.JSON 6.0–9.9×.
- **Save.** A one-thread bqz save takes 4.6–7.9× the time of a bqd save. A plain JSON save with
  Boost.JSON takes 1.3–1.6× the time of the bqz save, and an LZ4 save with msgpack-cxx 1.3–1.5×.

bqz is bqd in an LZ4 frame of independent 1 MiB blocks, so several threads can decompress it at
the same time. See
[The bqd and bqz Formats](bqd-and-bqz.md).

### 4. Third-party Formats on the samples: close to the native libraries

Relative to Barraquito's reader of the same Format (`bq-arena`):

| Load | Time |
|---|---|
| msgpack-cxx | 0.86–0.97× |
| Boost.JSON | 0.60–0.63× |
| RapidJSON | 1.6–1.9× |
| nlohmann/json | 3.7–4.8× |
| pugixml | 0.34–0.43× |

For binary Formats, Barraquito's readers are as fast as msgpack-cxx, because the Payload copy is
most of the work. For text Formats, Barraquito is faster than RapidJSON and nlohmann/json, and
slower than Boost.JSON and pugixml.

### 5. Parser files: slower than the fastest libraries

On the parser files, relative to Barraquito's arena read of the same Format:

| Read | Time |
|---|---|
| Boost.JSON | 0.63–0.76× (0.26–1.16× per file) |
| Boost.JSON in an arena | 0.45–0.52× |
| RapidJSON | 0.50–0.60× |
| nlohmann/json | 2.9–3.5× |
| msgpack-cxx | 0.20–0.31× |
| pugixml | 0.10–0.11× |

These libraries hold values in fixed-size nodes. A Barraquito Document gives each Entry a Key, a
Payload and Children, so that every Entry can change and be addressed by Path (see
[Tree architecture](tree-architecture.md)). Files with many small values show this cost most.

The JSON write ratios are less comparable: the Native Profile keeps numbers as text Payloads, so
`json:bq` writes them as JSON strings.

### Arena or default Document

A read into the default `bq::doc` takes, relative to the arena read:

- 1.6–1.75× for JSON, 1.6–2.1× for MessagePack and 1.2× for XML, on the parser files;
- 1.05–1.07× on Linux and 0.82× on Windows (0.58× on `base`), for bqd loads of the samples.

Most Entries of a `bq::doc` need one heap allocation. An arena hands out memory with a pointer
increment, so it helps most with many small Entries. Large binary Payloads gain less, and on
Windows a new arena is slower (see [Fresh memory](#fresh-memory)). Use an arena for short-lived
Documents with many Entries. See
[How to build Documents in a memory arena](../how-to/document/use-an-arena.md).

## Fresh memory

A load into a new arena writes every Payload byte into memory that the program has not used yet.
The operating system maps those pages on their first write, and that can cost more than the
copy. The `bq-arena-reuse` diagnostic rows load into an arena whose memory stays mapped between
loads. They show the cost of the mapping (see
[Benchmark results: Diagnostics](../reference/benchmark-results.md#diagnostics-loads-into-mapped-memory)).

- **On Linux, only very large Payloads pay, and not on every run.** glibc gives very large
  blocks new mappings and returns them on free, so each load can map their pages again. In the
  diagnostic run, only `texture-2582528830` paid (8× slower than with mapped memory). In the GCC
  run of the main results, `character-shape` paid instead: its bqd load took 4.8 ms there and
  1.4 ms in the diagnostic run. This is why the sample ratios move between runs, and why in that
  run bqz loads `character-shape` in 0.45× the time of bqd: the bqd load paid for new mappings
  and the bqz load did not.
- **On Windows, every sample pays.** A load into memory that is already mapped takes 0.30–0.51×
  the time of a load into a new arena, on all 7 samples. The Windows rows spread more (15–45%
  for most of them), but every sample shows the same gain.
- **The default `bq::doc` loads most samples faster than a new arena on Windows.** A probable
  cause is that the heap reuses its freed blocks, while a new arena takes new memory on each
  load. This cause is not confirmed.
- MessagePack shows the same, so the cost comes from the allocator and the operating system, not
  from the Format. To load many Documents in turn, keep one arena and its memory between the
  loads.

## Why the method is fair

- **One program, one build.** Each library works in its own in-memory form (DOM), in its default
  mode, built with the same compiler and flags (`-O2`/`/O2`, `NDEBUG`). The program measures
  speed only; the tests check that the content is correct.
- **The reference uses an arena**, because the fast libraries (Boost.JSON in an arena, RapidJSON,
  msgpack-cxx) build their DOM in an arena too. The `bq` rows show the cost of the default
  `bq::doc`.
- **Only the parsers differ.** Load rows time the parse only, not the file read. A load ends when
  every binary value is available as contiguous bytes, so the third-party rows of the text
  Formats decode base64 with the same function as Barraquito.
- **The saves favor the third-party libraries.** Their DOM already holds the base64 text, so
  their saves do not encode it. Barraquito's text writers do.
- **Interleaved rounds cancel drift.** The rows of one input run in turn, and each ratio compares
  two rows of the same round. A laptop that changes its clock speed slowly changes both rows
  together.

## Related

- [Benchmark results](../reference/benchmark-results.md): all tables and the machine
- [Run the benchmark](../how-to/benchmark/run-the-benchmark.md)
- [Compare two benchmark runs](../how-to/benchmark/compare-two-runs.md)
- [`benchmark` reference](../reference/benchmark.md): options, data folders, rows, result file
- [Memory and performance](memory-and-performance.md): why arenas and views are fast
- [The bqd and bqz Formats](bqd-and-bqz.md): the layout that makes loads fast
