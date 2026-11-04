# JSON speed report

`json_bench` (`src/bench/json_bench.cpp`) compares `bq::json` with Boost.JSON on the same machine
and compiler. Boost.JSON is used here only (header-only, through `<boost/json/src.hpp>`). Build,
result files, and MSVC: [Benchmarks](bench.md).

## Run

```sh
../bin/gcc-release/bench/json_bench path/to/data/*.json > ../bin/gcc-release/bench/json_bench.txt
```

The input is Boost.JSON's 14 benchmark files (`bench/data/` in the Boost.JSON repository:
`apache_builds.json`, `canada.json`, `citm_catalog.json`, `github_events.json`, `gsoc-2018.json`,
`instruments.json`, `marine_ik.json`, `mesh.json`, `mesh.pretty.json`, `numbers.json`,
`random.json`, `twitter.json`, `twitterescaped.json`, `update-center.json`). They are not part of
this repository; pass their paths on the command line. A path that cannot be read stops the
program with an error on stderr.

## Method

The method follows Boost.JSON's `bench.cpp` in a simpler form: one warm-up call, then 5 samples of
at least 0.3 s each, and the median. Speeds are MiB/s of the input size (for `write`, of the JSON
file the Document was read from).

| Measure | Barraquito | Boost.JSON |
|---|---|---|
| front end | JSON5 syntax loop into a null builder | null `basic_parser`, `number_precision::none` |
| read | `bq::json::read` into `bq::doc` | `json::parse` into `json::value`, default allocators |
| write | `bq::json::write` from `bq::doc` to a back inserter into an empty string | `json::serialize` |
| write reserved | as write, into a string with the output size reserved | as write |
| write span | `bq::json::write` into a `std::span<char>` of the output size | as write |
| JSON5 front end | as front end, on the JSON5 rendering | front end on the JSON file |
| JSON5 read | as read, on the JSON5 rendering | read on the JSON file |

The JSON5 rendering is made in the program from each input file: a leading comment, unquoted
names where possible, single-quoted strings, trailing commas, and a 2-space indent. Boost.JSON
cannot read it, so its JSON5 rows compare with Boost.JSON on the original JSON.

`ratio` is Barraquito / Boost.JSON; above 1 means Barraquito is faster. Expect about ±10% noise
between runs.

## Results

Summary of the runs of 2026-11-04 (ratio to Boost.JSON, range over the 14 files). GCC and Clang
use Boost 1.83, MSVC uses Boost 1.92. The MSVC column is from before the bulk character runs in
the emitter; its write rows are not yet measured again.

| Measure | GCC 14 | Clang 19 | MSVC 17.14 |
|---|---|---|---|
| front end | 0.32–0.90 | 0.32–0.89 | 0.26–0.74 |
| read into `bq::doc` | 0.22–0.87 | 0.22–0.83 | 0.13–0.61 |
| write from `bq::doc` | 0.19–0.67 | 0.17–0.69 | 0.07–0.54 |
| write reserved | 0.19–0.67 | 0.18–0.70 | 0.07–0.56 |
| write span | 0.33–0.98 | 0.33–0.96 | 0.08–0.68 |
| JSON5 front end | 0.32–0.97 | 0.27–0.88 | 0.24–0.87 |
| JSON5 read | 0.17–0.88 | 0.16–0.85 | 0.09–0.77 |

- The front end is slowest on files of short tokens (`numbers`, `update-center`, `citm_catalog`).
- Read is slowest on number arrays (`canada`, `mesh`, `numbers`): one Entry and one Payload
  allocation per element, so Document construction dominates.
- Write is slowest on string-heavy files (`github_events`, `twitter`, `twitterescaped`): 0.18–0.21
  through a back inserter, 0.33–0.36 into a span. Each string is scanned
  twice (text check, then escapes). The emitter copies runs of characters that need no escape in
  one step when the sink is sized or unbounded, and writes base64 with the eager
  `bq::base_encode`. Strings longer than 256 bytes are written as `$b64`: 81% of the `gsoc-2018`
  output is base64, and Barraquito writes 16% more bytes than Boost.JSON there (3.9 MB from a
  3.3 MB input). Its `write span` went from 166 to 1122 MiB/s (GCC) and from 214 to 1213 MiB/s
  (Clang) with the bulk runs; other string-heavy files gained 50–80% into a span.
- Reserving the output size changes write speed by less than the noise. Writing into a span is
  1.3–4× faster than through a back inserter (4× on `gsoc-2018`): the per-character `push_back`
  now costs more than the emitter. On MSVC a span gained only 5–30% before the bulk runs: there
  the emitter itself dominated.
- MSVC builds Documents more slowly than GCC and Clang: `read` on `canada`, `marine_ik`, and
  `mesh` runs at 51–62 MiB/s (GCC 92–108).

The front end consumes runs of plain bytes (string content, digits, white space) in one step on
contiguous input. Input-only ranges read byte by byte and count line and column for every byte.
