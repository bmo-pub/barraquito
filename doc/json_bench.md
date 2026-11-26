# JSON speed report

`json_bench` (`src/bench/json_bench.cpp`) compares `bq::json` with Boost.JSON on the same machine
and compiler. Boost.JSON is used here only (header-only, through `<boost/json/src.hpp>`). Build,
result files, and MSVC: [Benchmarks](bench.md).

## Run

```sh
json_bench [--sinks] [--measure=<name>,...] <file>...
```

The input is Boost.JSON's 14 benchmark files (`bench/data/` in the Boost.JSON repository:
`apache_builds.json`, `canada.json`, `citm_catalog.json`, `github_events.json`, `gsoc-2018.json`,
`instruments.json`, `marine_ik.json`, `mesh.json`, `mesh.pretty.json`, `numbers.json`,
`random.json`, `twitter.json`, `twitterescaped.json`, `update-center.json`). They are not part of
this repository. With `dep/json` present ([dep/README.md](../dep/README.md), "Test corpora"), the
build passes the folder `dep/json/bench/data` to the program, and `json_bench` with no file
arguments runs all 14 files from it (sorted by name). Without `dep/json` and with no file
arguments, the program stops with an error on stderr. A path that cannot be read stops the program
with an error on stderr.

For everyday profiling, use the core run on six files. Set `DATA` to the `bench/data` directory
(`dep/json/bench/data`):

```sh
../bin/gcc-release/bench/json_bench $DATA/canada.json $DATA/numbers.json \
    $DATA/citm_catalog.json $DATA/twitter.json $DATA/twitterescaped.json $DATA/gsoc-2018.json
```

```bat
..\bin\msvc-release\bench\json_bench.exe %DATA%\canada.json %DATA%\numbers.json ^
    %DATA%\citm_catalog.json %DATA%\twitter.json %DATA%\twitterescaped.json %DATA%\gsoc-2018.json
```

For milestone reports, use the full run on all 14 files with the sink rows:

```sh
../bin/gcc-release/bench/json_bench --sinks > ../bin/gcc-release/bench/json_bench.txt
```

Flags come before the files. An unknown flag or measure name stops the program with an error on
stderr.

- `--measure=<name>,...` runs only the named measures, in the order of the Method table.
  Names: `front-end`, `read`, `write`, `write-reserved`, `write-span`, `write-ostream`,
  `interop-read`, `interop-write`, `json5-front-end`, `json5-read`. Without it, all measures except the sink rows run.
- `--sinks` adds the sink rows (`write-reserved`, `write-span`, `write-ostream`).

The program measures a Boost.JSON reference only when a selected row needs it.

## Method

The method follows Boost.JSON's `bench.cpp` in a simpler form: one warm-up call, then 5 samples of
at least 0.3 s each, and the median. Speeds are MiB/s of the input size (for `write`, of the JSON
file the Document was read from).

| Measure | Barraquito | Boost.JSON |
|---|---|---|
| front end | JSON5 syntax loop into a null builder | null `basic_parser`, `number_precision::none` |
| read | `bq::json::read` into `bq::doc` | `json::parse` into `json::value`, default allocators |
| write | `bq::json::write` from `bq::doc` to a back inserter into an empty string | `json::serialize` |
| write reserved (sink) | as write, into a string with the output size reserved | as write |
| write span (sink) | `bq::json::write` into a `std::span<char>` of the output size | as write |
| write ostream (sink) | `bq::json::write` through a `std::ostreambuf_iterator` into a `std::ostringstream` | as write |
| interop read | as read, with `bq::format::interop` | as read |
| interop write | as write, with `bq::format::interop`, from the Interop Document | as write |
| JSON5 front end | as front end, on the JSON5 rendering | front end on the JSON file |
| JSON5 read | as read, on the JSON5 rendering | read on the JSON file |

The program reads the Document for `write` and `interop write` once per input file, before the
timed loop, with the Profile of the row. There are no JSON5 Interop rows.

Rows marked (sink) run only with `--sinks` or when `--measure` names them.

The JSON5 rendering is made in the program from each input file: a leading comment, unquoted
names where possible, single-quoted strings, trailing commas, and a 2-space indent. Boost.JSON
cannot read it, so its JSON5 rows compare with Boost.JSON on the original JSON.

`ratio` is Barraquito / Boost.JSON; above 1 means Barraquito is faster. Expect about ±10% noise
between runs.

## Results

Summary of the runs of 2026-11-05 (ratio to Boost.JSON, range over the 14 files). GCC and Clang
use Boost 1.83, MSVC uses Boost 1.92.

| Measure | GCC 14 | Clang 19 | MSVC 17.14 |
|---|---|---|---|
| front end | 0.34–0.92 | 0.29–0.84 | 0.27–0.74 |
| read into `bq::doc` | 0.23–0.86 | 0.22–0.83 | 0.16–0.63 |
| write from `bq::doc` | 0.27–0.92 | 0.32–0.97 | 0.30–0.73 |
| write reserved | 0.31–0.94 | 0.38–0.98 | 0.31–0.81 |
| write span | 0.35–1.08 | 0.47–1.19 | 0.35–0.97 |
| write ostream | 0.18–0.75 | 0.23–0.90 | 0.19–0.46 |
| JSON5 front end | 0.32–0.96 | 0.32–0.96 | 0.24–0.90 |
| JSON5 read | 0.17–0.90 | 0.16–0.81 | 0.11–0.83 |

- The front end is slowest on files of short tokens (`numbers`, `update-center`, `citm_catalog`).
- Read is slowest on number arrays (`canada`, `mesh`, `numbers`): one Entry and one Payload
  allocation per element, so Document construction dominates.
- Write is slowest on string-heavy files (`github_events`, `twitter`, `twitterescaped`): 0.30–0.42
  through a back inserter, 0.36–0.42 into a span. Each string is scanned
  twice (text check, then escapes). The emitter copies runs of characters that need no escape in
  one step when the sink is sized or unbounded, and writes base64 with the eager
  `bq::base_encode`. Until 2026-11-26, strings longer than 256 bytes were written as `$b64`: 81%
  of the `gsoc-2018` output was base64, and Barraquito wrote 16% more bytes than Boost.JSON there
  (3.9 MB from a 3.3 MB input). Now the limit is 16 KiB (ADR 0034): 2 `$b64` objects (1041
  base64 characters) are left, and the output (3.07 MB) is the size of Boost.JSON's. GCC `write`
  stays at 0.58 (1063 MiB/s), `write span` 0.72: escaping text costs as much as base64 per input
  byte. On the other five core files the write ratios did not change (core run, GCC).
  `gsoc-2018` `write span` went from 166 to 1122 MiB/s (GCC) and from 214 to 1213 MiB/s (Clang)
  with the bulk runs; other string-heavy files gained 50–80% into a span.
- A back inserter into a container that can append a range (`append_range` or
  `insert(end, first, last)`, as `std::string` and `std::vector<char>`) collects characters in a
  4096-character buffer and appends them in one call (JSON ticket 11). Through it, `write`
  reaches 0.75–0.86 (GCC), 0.86–1.01 (Clang), and 0.82–0.96 (MSVC) of `write span`; before, a
  span was 1.3–4× faster than the per-character `push_back`. Most of the remaining gap on large
  outputs is the growth of the string: `write reserved` is closer to `write span`. MSVC
  `gsoc-2018` is the outlier: `write` 0.57 of `write span`, `write reserved` 0.84.
- `write ostream` is 1.4–2.3× (GCC), 1.2–2.8× (Clang), and 1.4–3.0× (MSVC) slower than
  `write span`: an `ostreambuf_iterator` writes one character per call.
  The standard iterator gives no access to its stream buffer, so a buffered `sputn` sink is not
  built (JSON ticket 13, wontfix). For speed, write to a back inserter into a `std::string` (or
  into a span) and pass the result to the stream in one call.
- The text check accepts a printable ASCII byte with one range check before the UTF-8 decode
  (JSON ticket 15). Clang `write span` gained 7–19% on 10 files (`github_events` 713 → 817,
  `update-center` 464 → 534 MiB/s); GCC and MSVC changed within noise or gained a little.
- The emitter finds the next byte to escape 8 bytes per step on contiguous input (JSON ticket
  18). Core runs of 2026-11-07, GCC and Clang: Native `write` and `write span` gained 6–22% on
  `canada`, `numbers`, `twitter`, `twitterescaped`, and `gsoc-2018` (Native numbers are quoted
  strings, so they pass through the scan); `citm_catalog` changed within noise or gained a
  little. On MSVC `write` gained 34–58% on all six files (`twitter` 347 → 543, `citm_catalog`
  662 → 962 MiB/s, `numbers` ratio 1.03): the old scan called a `switch` for each byte.
- The builder pushes a frame only for a mapping or sequence, not for each scalar and member (JSON
  ticket 14). GCC `read` gained 2–8% on most files; Clang and MSVC changed within noise.
  Number-heavy files (`canada`, `mesh`, `numbers`) gained little: allocation dominates there.
- On MSVC, base64 was slow until the encoder stopped calling member functions of the alphabet
  template argument for each character (JSON ticket 12): `gsoc-2018` `write span` went from 72 to
  719 MiB/s (ratio 0.08 → 0.86). `github_events`, `twitter`, and `twitterescaped` into a span went
  from 0.21–0.23 to 0.33–0.39.
- MSVC builds Documents more slowly than GCC and Clang: `read` on `canada`, `marine_ik`, and
  `mesh` runs at 55–66 MiB/s (GCC 103–128).

### Interop Profile

Core runs of 2026-11-06 (GCC, Clang) and 2026-11-07 (MSVC) (6 files,
`--measure=read,write,interop-read,interop-write`), ratio to Boost.JSON (the bullets give the
change from the Native row of the same run):

| Measure | GCC 14 | Clang 19 | MSVC 17.14 |
|---|---|---|---|
| interop read | 0.12–0.84 | 0.11–0.89 | 0.10–0.51 |
| interop write | 0.26–1.50 | 0.36–1.57 | 0.21–0.94 |

- `interop read` is 37–51% slower than `read` on number arrays (`canada`, `numbers`): each number
  gets a `$t:num` tag child (now the `$bq:t` → `num` child), so one more Entry and one more Key per number. On `citm_catalog`,
  `twitter`, and `twitterescaped` it is 17–21% slower; on `gsoc-2018` it is 1% slower (GCC) and 10% faster (Clang).
  MSVC is the same: 39–52% slower on `canada` and `numbers`, 15–21% on the mixed files, 2% faster
  on `gsoc-2018`.
- `interop write` is 18–52% faster than `write` on `canada`, `numbers`, and `citm_catalog`: number
  tokens are written verbatim, without quotes and the text check. It is 4–13% slower on `twitter`
  and `twitterescaped`. We did not measure the cause. On MSVC the gain is smaller or negative:
  `numbers` +39%, `citm_catalog` +4%, `canada` −13%.
- `gsoc-2018` `interop write` was 427 MiB/s on GCC and 723 on Clang, against 858 and 949 for
  `write`; MSVC 175 against 428 (ratio 0.21). The Native writer writes long strings with the
  `$b64` Marker and the bulk base64 encoder; the Interop writer escapes them as text, and the
  byte-by-byte escape scan was about 80% of its time (GCC). With the 8-byte scan (JSON ticket 18,
  core runs of 2026-11-07), it is 903–916 MiB/s on GCC (+107%) and 1071–1073 on Clang (+41–43%),
  about 0.9 of Native `write` in the same run. `twitter` and `twitterescaped` `interop write`
  gained 21–27%; `canada` and `numbers` (number tokens, no scan) changed within noise. On MSVC
  it went from 175 to 581 MiB/s (ratio 0.21 → 0.74), equal to Native `write`; `twitter` and
  `twitterescaped` `interop write` gained 60–72%. MSVC `canada` `interop write` is 26% below
  `write`; number tokens do not use the scan, and this is not yet diagnosed.
- MSVC Native `write` in the Interop run is 7–15% below the run of 2026-11-05 on `numbers`,
  `citm_catalog`, `twitter`, and `twitterescaped` (`citm_catalog` 781 → 662 MiB/s; Boost.JSON
  unchanged). Not yet confirmed by a second run.

The front end consumes runs of plain bytes (string content, digits, white space) in one step on
contiguous input. Input-only ranges read byte by byte and count line and column for every byte.
