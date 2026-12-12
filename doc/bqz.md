# Compressed bqd (bqz)

`#include <bq/format/bqz.hpp>`

bqz (compressed bqd) is a Format for Documents that stores plain [bqd](bqd.md) in a standard
[LZ4 Frame](https://github.com/lz4/lz4/blob/dev/doc/lz4_Frame_format.md) (ADR 0025). The LZ4
command line tool can open it: `lz4 -d data.bqz` gives a valid bqd file, and bqz reads what
`lz4 data.bqd` writes.

```cpp
bq::doc const tree = bq::make_doc({{"name", "barraquito"}, {"port", "8080"}});

std::vector<std::byte> bytes;
bq::bqz.write(tree, std::ranges::subrange(std::back_inserter(bytes), std::unreachable_sentinel));
auto const back = bq::bqz.read<bq::doc>(bytes);   // std::expected<bq::doc, bq::format::error>
auto const view = bq::bqz.view(std::move(bytes)); // std::expected<bq::doc_view, bq::format::error>

bq::mux.write(tree, std::filesystem::path("data.bqz"));
bq::doc const loaded = bq::mux.read(std::filesystem::path("data.bqz"));
```

- Object `bq::bqz`, namespace `bq::format::bqz`, Format name `"bqz"`, Format id
  `bq::format::id::bqz`.
- `bq::bqz.read` decodes the frame block by block and gives the blocks to bqd's parser. It does
  not keep the full decompressed bytes.
- `bq::bqz.view(input)` decodes the full frame into one new buffer, then builds a read-only
  [Document View](doc_view.md) over it with bqd's view code. It takes the same inputs as
  `bq::bqd.view`. An owned input (for example a `std::vector<std::byte>` or a
  [`bq::mapped_file`](mapped_file.md)) is released before the call returns: the view does not
  need the compressed bytes. Memory: the raw bqd size plus the view's arena.
- `bq::bqz.write` runs bqd's writer and compresses each full block. It cannot know the
  compressed size in advance, so it does not reserve room in a container output, and a
  `back_inserter` or a `std::ostringstream` grows as blocks arrive. To save fast into a container,
  reserve the expected size or reuse a buffer (`clear()` keeps the capacity): this is as fast as
  writing into a `std::span`. Without it, a save of data that compresses little can take about
  2–3× as long (GCC, `graphics` sample: 17.5 ms against 7.0 ms).

  ```cpp
  bytes.clear();
  bytes.reserve(expected_size); // for example the size of the last save
  bq::bqz.write(tree, std::ranges::subrange(std::back_inserter(bytes), std::unreachable_sentinel));
  ```
- File extension `bqz` (matched without case). Detection is by extension only (ADR 0026).
  `bq::bqd.read` does not detect LZ4 input.
- Build flag `BQ_FORMAT_BQZ`, on when lz4 is found (see [Build](#build)).
- One Profile, `native`, as for bqd.
- The Multiplexer reaches bqz through `bq::format::bqz::mux_base()`, for `bq::mux` and
  `bq::pmr::mux`.

## Wire format

### What the writer writes

One LZ4 Frame. All numbers are little-endian.

| Part | Bytes | Value |
|---|---|---|
| Magic | 4 | `04 22 4D 18` (0x184D2204) |
| FLG | 1 | `0x68`: version 01, independent blocks, no block checksum, content size present, no content checksum, no dictionary id. `0x6C` with `content_checksum`: the same, with the content checksum |
| BD | 1 | block maximum: `0x40` (64 KiB), `0x50` (256 KiB), `0x60` (1 MiB, default), `0x70` (4 MiB) |
| Content size | 8 | the number of raw bqd bytes |
| HC | 1 | the header checksum: `(XXH32(FLG … content size, seed 0) >> 8) & 0xFF` |
| Blocks | | each: a u32 block header, then the block data |
| End mark | 4 | `00 00 00 00` |
| Content checksum | 4 | only with `content_checksum`: XXH32 (seed 0) of the raw bqd bytes |

- The raw bytes are the bytes that `bq::bqd.write` writes with the same `max_alignment` and
  `max_run`. Alignment is relative to the raw bytes, so a view over the decoded buffer has the
  same alignment as a view over a plain bqd file.
- Each block holds exactly the block maximum of raw bytes; only the last block is shorter. An
  empty Document has no blocks (19 bytes in total, 23 with `content_checksum`).
- Block header: bit 31 set means that the data is stored uncompressed; bits 0–30 are the data
  size. A block is stored compressed only if the compressed data is smaller than the raw data.
  The output is the same for each value of `threads`.
- The writer writes no block checksums. It writes the content checksum only with
  `content_checksum = true`; the checksum covers the raw bytes in order for each value of `threads`.

### What the reader accepts

Any standard LZ4 Frame that the `lz4` CLI writes (ADR 0025):

- content size present or missing;
- independent or linked blocks;
- block checksums and the content checksum. The reader always verifies them when they are
  present;
- blocks shorter than the block maximum at any position;
- skippable frames (magic `0x184D2A50`–`0x184D2A5F`), at any position. The reader skips them;
- joined frames. The raw bytes of all data frames are one raw bqd stream, so two joined bqd files
  give bqd's `trailing_data`. Only skippable frames (no data frame) give an empty Document.

The reader rejects:

- a dictionary id, and the legacy LZ4 format (magic `0x184C2102`): `unsupported_frame`;
- an empty input: `truncated_frame`. This is different from plain bqd, where an empty input is
  the empty Document.

## Options

```cpp
namespace bq::format::bqz {
struct read_options {
    std::size_t max_depth = 64;
    std::size_t max_entries = 4194304;
    std::size_t max_size = std::size_t(1) << 32;   // raw bytes; 0 = no limit; SIZE_MAX on 32-bit
    std::size_t threads = 1;                        // 0 = max_concurrency()
};
struct write_options {
    std::size_t max_alignment = 64;     // as bqd
    std::size_t max_run = 16;           // as bqd
    std::size_t acceleration = 1;       // 1 = LZ4 level 1; N = `lz4 --fast N`; at most 65537
    std::size_t block_size = 1048576;   // 65536, 262144, 1048576 or 4194304
    std::size_t threads = 1;            // 0 = max_concurrency()
    bool content_checksum = false;      // XXH32 of the raw bytes after the end mark
};
}
```

- `max_depth`, `max_entries`, `max_alignment` and `max_run` have bqd's meaning and defaults, and
  apply to the raw bqd bytes.
- `threads` is the maximum number of threads that one call can use, the calling thread included.
  See [Threads](#threads).
- Invalid write options fail with `write_errc::invalid_option` at offset 0, before the writer
  writes a byte: `max_alignment` as for bqd, `acceleration` 0 or above 65537, or a `block_size`
  that is not one of the four values.

### Settings keys

Settings for bqz are under the `bqz` key of the Settings Document. Values are decimal numbers;
`content_checksum` is `true` or `false`.
Settings under `bqd` have no effect on bqz, and Settings under `bqz` have no effect on bqd.

| Key | Option |
|---|---|
| `max_depth` | `read_options::max_depth` |
| `max_entries` | `read_options::max_entries` |
| `max_size` | `read_options::max_size` |
| `threads` | `read_options::threads` and `write_options::threads` (one key for the two sides) |
| `max_alignment` | `write_options::max_alignment` |
| `max_run` | `write_options::max_run` |
| `acceleration` | `write_options::acceleration` |
| `block_size` | `write_options::block_size` |
| `content_checksum` | `write_options::content_checksum` |

```cpp
auto const settings = bq::make_doc({{"bqz", {{"max_size", "0"}, {"threads", "4"}}}});
bq::doc const loaded =
    bq::mux.read(std::filesystem::path("data.bqz"), bq::format::id::detect, {}, settings);
```

An unknown key is `mux::errc::unknown_setting`; a value that does not decode is
`mux::errc::invalid_setting`. A write option that decodes but is not valid fails at write time
with `write_errc::invalid_option`.

## Limits

The input is untrusted. `max_depth` and `max_entries` apply to the raw bqd bytes, as in bqd.
`max_size` limits the number of raw (decompressed) bytes, because one compressed byte can become
about 255 raw bytes and a frame header can claim any content size. `0` means no limit.

- Before it allocates, the reader adds the content sizes of the frame headers. If the sum is more
  than `max_size`, the call fails with `size_limit` at the raw offset where that frame starts
  (0 for the first frame).
- While it decodes, raw bytes past `max_size` fail with `size_limit` at raw offset `max_size`.
- Lengths and counts are checked against the raw bytes that are left, as bqd checks them against
  the input. With content sizes in all data frames, a length past the total is `unexpected_end`
  at the raw total, as plain bqd reports it. Without content sizes, the bound is `max_size`, and
  a length past it is `size_limit` at raw offset `max_size`.
- For a counted container, the reader reserves at most the number of Entries left under
  `max_entries`.

**Allocation:** a frame can still claim up to `max_size` raw bytes. `read` allocates a long
Payload before its bytes arrive, and `view` allocates the total content size at the start. With
the default, one small input can make the reader allocate up to 4 GiB. For untrusted input, set
`max_size` to the largest Document that you expect.

## Errors

`bq::format::bqz::read_errc` and `write_errc` (categories `bq.bqz.read` and `bq.bqz.write`).
`read_error` is `bq::format::error`. Its `offset` is a **raw** offset (in the decompressed bqd
bytes, counted across all data frames) or a **compressed** offset (in the input), as the table
shows. A compressed offset is the position of the frame part that fails: the magic, the FLG byte
for flag errors, the block header, the checksum or the end mark.

| Code | Offset | Condition | Cases |
|---|---|---|---|
| `syntax`, `unexpected_end`, `trailing_data`, `depth_limit`, `entry_limit` | raw | as in bqd | bqd's errors in the raw bytes ([bqd errors](bqd.md#errors)); the values are the same as in `bqd::read_errc` |
| `truncated_frame` | compressed | `syntax` | the input ends inside a frame (header, block header, block data, checksum or end mark), or is empty. 1–3 bytes after a frame are also `truncated_frame` |
| `bad_frame` | compressed | `syntax` | a bad magic, a version that is not 01, a reserved bit set, a bad header checksum, a block maximum code that is not 4–7, or bytes after a frame that do not start a frame |
| `bad_block` | compressed | `syntax` | the LZ4 decode fails, or a block is larger than the frame's block maximum |
| `checksum_mismatch` | compressed | `syntax` | a block checksum or the content checksum does not match |
| `size_mismatch` | compressed | `syntax` | a frame decodes to more or fewer bytes than its content size |
| `unsupported_frame` | compressed | `unsupported` | a dictionary id, or the legacy format |
| `size_limit` | raw | `size_limit` | `max_size` is exceeded (see [Limits](#limits)) |
| `write_errc::sink_full` | compressed bytes written | `sink_full` | the output is full. The bytes before the offset are written |
| `write_errc::invalid_value` | — | `invalid_value` | not used by the writer; the value is kept |
| `write_errc::invalid_option` | 0 | `invalid_value` | an invalid write option (see [Options](#options)) |

- The first error in input order wins, as a serial reader finds it. The parallel paths give the
  same code and offset as the serial path. Exception: the `max_size` check of the content sizes
  runs before all other checks.
- `view` decodes all of the input before it builds the view. So in `view`, a frame error (for
  example a bad content checksum) wins over a bqd error earlier in the raw bytes. `read` gives the
  bqd error.

## Threads

Threads are off by default (`threads = 1`). With `threads = 1`, a call reads no Executor and has
no threading cost. With more, the call takes its helper threads from the current
[Executor](executor.md) (`bq::current_executor()`, read once per call), or starts its own threads
and joins them when no Executor is installed. The calling thread always works too, so a call on
a busy or one-thread pool, or a call from inside a job of the same pool, does not deadlock.

| Call | Threads used (caller included) | Work of the helpers |
|---|---|---|
| `read` | `min(threads', 4, blocks)` | decode blocks ahead; the calling thread parses |
| `view` | `min(threads', blocks)` | decode blocks into their positions in the buffer |
| `write` | `min(threads', blocks)` | compress blocks; the calling thread writes bqd and puts the blocks in order |

- `threads'` is `threads`, or `max_concurrency()` of the current Executor when `threads` is 0
  (without an Executor: the hardware thread count, at least 1).
- With fewer than 2 blocks, the call is serial.
- `read` and `view` are serial for a data frame with linked blocks or without a content size
  (the default output of the `lz4` CLI has no content size). The output of `bq::bqz.write` is
  always ready for threads.
- The `read` cap of 4 is fixed: 4 and 6 threads were equal within noise, 8 threads were 7–16%
  slower.
- `read` into a `bq::pmr::doc` can use helpers: they never touch the Tree.
- The output of `write` is the same bytes for each value of `threads`.

**Block size:** a larger block gives a smaller output and a faster decode, but fewer blocks to
share between threads. 4 MiB blocks make parallel `read` useless in practice. 64 KiB blocks make
the output about 4.6% larger and the decode about 22% slower. The default, 1 MiB, is a good
balance. Measured results are in [bench.md](bench.md#bqz-results).

## Build

bqz needs [lz4](../dep/README.md#lz4) (the `lib/` sources, BSD-2-Clause) in `dep/lz4` or in
`BQ_LZ4_ROOT`. The build compiles lz4 into `barraquito` with internal linkage, so a program can
also link its own lz4. Public headers do not include `lz4.h` or `xxhash.h`.

- Without lz4, the build prints a note and has no bqz (no library code, tests or bench rows).
  Plain bqd does not change.
- `formats=bqz` without lz4 is an error.
