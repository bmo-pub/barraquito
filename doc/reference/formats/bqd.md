# Barraquito Document Format (bqd)

`#include <bq/format/bqd.hpp>`

The Barraquito Document Format is a binary Format for Documents, made for fast load and save.
In the rest of this page it is called bqd. A bqd input holds a Document's Keys, Payloads and
containers, and nothing else: it has no types, no header and no media type.

```cpp
bq::doc const tree = bq::make_doc({{"name", "barraquito"}, {"port", "8080"}});

std::vector<std::byte> bytes;
bq::bqd.write(tree, std::ranges::subrange(std::back_inserter(bytes), std::unreachable_sentinel));
                                                  // reserves the exact size, then writes
auto const back = bq::bqd.read<bq::doc>(bytes);   // std::expected<bq::doc, bq::format::error>

bq::mux.write(tree, std::filesystem::path("data.bqd"));
bq::doc const loaded = bq::mux.read(std::filesystem::path("data.bqd"));
```

- Object `bq::bqd`, namespace `bq::format::bqd`, Format name `"bqd"`.
- `bq::bqd.view(input)` builds a read-only [Document View](../api/doc_view.md) that copies no Keys and
  no Payloads.
- File extensions `bqd` and `bqdoc` (matched without case). Detection is by extension only.
- Build flag `BQ_FORMAT_BQD`, on by default.
- One Profile, `native`. There is no Interop Profile.
- The Multiplexer reaches bqd through `bq::format::bqd::mux_base()`, for `bq::mux` and
  `bq::pmr::mux`.
- [bqz](bqz.md) (compressed bqd) stores bqd in a standard LZ4 Frame.

## Wire format

A bqd input is a byte sequence. It holds the root's Payload and Children, followed by the
Entries of each container. Each part starts with a **lead byte**, which names the part and the
width of the number after it. All numbers are little-endian unsigned integers of 1, 4 or 8 bytes.

### Lead bytes

| Part | Form | Lead byte | Followed by |
|---|---|---|---|
| Key | unprefixed | none: the first byte is a class byte | the rest of the Key, up to a reserved byte or the end of input |
| Key | u8 / u32 / u64 length | `0x01` / `0x02` / `0x03` | the length, then the Key bytes |
| Key | empty | omitted (see [Implicit empty Key](#implicit-empty-key)), else `0x01 0x00` | |
| Payload | unprefixed | `~` (0x7E) | the Payload bytes, up to a reserved byte or the end of input |
| Payload | u8 length | `` ` `` (0x60) | the length, then the Payload bytes |
| Payload | u32 / u64 length | `0x04` / `0x05` | the length, then the Payload bytes |
| Payload | empty | omitted (a length 0 is also accepted) | |
| Container | u8 count | `^` (0x5E) | the Entry count, then that many Entries |
| Container | u32 / u64 count | `0x06` / `0x07` | the Entry count, then that many Entries |
| Container | end-marked | `{` (0x7B) | Entries, then `}` (0x7D) |
| Container | empty | omitted (a count 0 and `{}` are also accepted) | |
| Size | u8 / u32 / u64 | `0x11` / `0x12` / `0x13` | a number that readers skip |
| Filler | | `0x00`, `\t`, `\n`, `\r` | nothing |

**Reserved bytes** are `0x00`–`0x1F`, `0x7F` and `` ~ ` ^ { } ``. Every other byte is a
**class byte**: space, all other printable ASCII and `0x80`–`0xFF`. The unused reserved bytes
(`0x08`, `0x0B`, `0x0C`, `0x0E`–`0x10`, `0x14`–`0x1F`, `0x7F`) are kept for later use; a reader
rejects them.

### Grammar

```
input     := filler* [root] filler*
root      := [payload] [size] [container]
entry     := [key] [payload] [size] [container]
key       := run | 0x01 u8 bytes | 0x02 u32 bytes | 0x03 u64 bytes
payload   := '~' run | '`' u8 bytes | 0x04 u32 bytes | 0x05 u64 bytes
container := '^' u8 entry{n} | 0x06 u32 entry{n} | 0x07 u64 entry{n} | '{' entry* '}'
size      := 0x11 u8 | 0x12 u32 | 0x13 u64
run       := class-byte+
filler    := 0x00 | 0x09 | 0x0A | 0x0D
```

- Fillers can come before any lead byte, in runs of any length, and after the root.
- The parts of an Entry come in the order Key, Payload, size, container. Each part is optional.
- A run ends at the first reserved byte or at the end of the input.
- An empty input is the empty Document. The first non-filler byte must be a root lead byte.
- Bytes after the root that are not fillers are a read error.
- The size part is reserved for a later lazy reader. Readers skip it; writers do not write it.

### Implicit empty Key

An Entry that starts with a Payload, size or container lead byte has an empty Key. The reader
takes each part for the current Entry while the order (Key, Payload, size, container) allows it.
A lead byte for a part at an earlier or the same step starts the next Entry.

The writer omits an empty Key only if the Entry is the first in its container, or if the last
finished Entry already has a part at the same or a later step than this Entry's first part.
Else it writes `0x01 0x00`. A fully empty Entry is always `0x01 0x00`. The last finished Entry
is the previous sibling, or, if that sibling has a counted container, its deepest last
Descendant.

Example: `tags{~fast~small}` is a Sequence of two Entries with empty Keys.

### Runs

An unprefixed Key or Payload (a **run**) is one or more class bytes. The writer uses a run for a
non-empty Key or Payload whose bytes are all class bytes and whose length is at most `max_run`
(default 16). Else it uses the length-prefixed form of the smallest width. When a run Key would
follow a class byte (the end of a run, a count, or the last byte of a length-prefixed Key or
Payload), the writer puts one `0x00` filler first. Keys are opaque bytes:
neither form checks UTF-8. Readers accept runs of any length.

## The text-editable subset

A text editor can write bqd with only class bytes, `~`, `{`, `}` and the fillers (tab, line
feeds): unprefixed Keys and Payloads, end-marked containers and fillers between Entries.

```
{name~barraquito
version~1.4.2
server{host~localhost
port~8080}
tag~fast
tag~small}
```

A Key or Payload that holds a reserved byte (for example `~`, `{` or a line feed; a space is a
class byte) needs a length prefix, which is binary. The writer always writes
counted containers (`^`, `0x06`, `0x07`), so its output is not in this subset. The writer
writes the same Document as:

```
^\x05name~barraquito\0version~1.4.2\0server^\x02host~localhost\0port~8080\0tag~fast\0tag~small
```

## Alignment

- The alignment base is the first byte that one `write` call emits, not the stream position.
- The writer aligns the start of each length-prefixed Payload's bytes to
  `min(max_alignment, bit_floor(size))`, with `0x00` fillers before the Payload lead byte.
  Readers only skip the fillers; they do not compute the padding.
- Runs (`~`) are not aligned.
- `max_alignment = 1` turns padding off.

## Options

```cpp
namespace bq::format::bqd {
struct read_options {
    std::size_t max_depth = 64;
    std::size_t max_entries = 4194304;
};
struct write_options {
    std::size_t max_alignment = 64;   // a power of two, at most 4096
    std::size_t max_run = 16;         // 0: never a run; SIZE_MAX: a run whenever possible
};
}
```

Lengths and counts always use the smallest width that fits. The writer writes counted
containers only, and no size part.

### Settings keys

Settings for bqd are under the `bqd` key of the Settings Document. Values are decimal numbers.

| Key | Option |
|---|---|
| `max_depth` | `read_options::max_depth` |
| `max_entries` | `read_options::max_entries` |
| `max_alignment` | `write_options::max_alignment` |
| `max_run` | `write_options::max_run` |

```cpp
auto const settings = bq::make_doc({{"bqd", {{"max_alignment", "1"}, {"max_depth", "16"}}}});
bq::mux.write(tree, bytes, bq::format::id::bqd, {}, settings);
```

An unknown key is `mux::errc::unknown_setting`; a value that does not decode, or a Payload on the
`bqd` Settings, is `mux::errc::invalid_setting`. A `max_alignment` that decodes but is not a power
of two up to 4096 fails at write time with `write_errc::invalid_value`, before any byte is written.

## Limits

The input is untrusted. Every length, count and fixed-width field is checked against the input
before use. `max_depth` and `max_entries` have the meaning of the other Formats: `0` means no
limit. `max_entries` is counted per Entry, also in counted containers. There is no option that
skips the checks.

## Errors

`bq::format::bqd::read_errc` and `write_errc` (categories `bq.bqd.read` and `bq.bqd.write`).
`read_error` is `bq::format::error`; its `offset` is a byte offset in the input.

| Code | Condition | Cases |
|---|---|---|
| `read_errc::syntax` | `syntax` | an unknown or unused reserved byte where a lead byte is expected; `}` outside `{`; a class byte where it cannot start a Key; a first non-filler byte that is not a root lead byte |
| `read_errc::unexpected_end` | `syntax` | a fixed-width field, length or count that reaches past the input; a `{` without its `}` |
| `read_errc::trailing_data` | `syntax` | non-filler bytes after the root |
| `read_errc::depth_limit` | `depth_limit` | `max_depth` exceeded |
| `read_errc::entry_limit` | `entry_limit` | `max_entries` exceeded |
| `write_errc::sink_full` | `sink_full` | the Sink is full |
| `write_errc::invalid_value` | `invalid_value` | `max_alignment` not a power of two or above 4096 |
