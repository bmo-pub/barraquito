# Formats: common rules

A **Format** reads serialized input into a Document and writes a Document back. This page holds
the rules that every Format shares. [Profiles, Markers and Annotations](profiles.md) holds the
mapping rules of the Profiles, and [Multiplexer](mux.md) the run-time selection of a Format.
Each Format's page holds its own rules:
[bqd](bqd.md), [bqz](bqz.md), [JSON](json.md), [YAML](yaml.md), [TOML](toml.md),
[CBOR and MessagePack](cbor_msgpack.md), [UBJSON](ubjson.md), [BSON](bson.md), [XML](xml.md),
[CSV](csv.md), [Unreal INI](ue_ini.md).

```cpp
#include <bq/format/json.hpp>

auto doc = bq::json.read(R"({"a": "1"})"sv);                     // std::expected<bq::doc, …>
auto typed = bq::json.read(text, bq::profile::interop, {.max_depth = 8});
std::string out;
bq::json.write(*doc, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel));
bq::json.write(*doc, std::cout);
```

## Format objects

Each Format is an object in `bq` (`bq::json`, `bq::yaml`, …) of type
`bq::format::frontend<bq::format::<name>::backend>`, in `<bq/format/<name>.hpp>`. The frontend has
the same members for every Format:

- `read<Tree = bq::doc>(input[, profile][, options][, allocator])`
- `write(tree, output[, profile][, options])`
- the aliases `read_options`, `write_options`, `read_error`, `write_error`, `read_errc`,
  `write_errc` and `profiles`.

`read` and `write` return `std::expected` and never throw, except allocator exceptions. For a
throwing API that selects the Format at run time, use the [Multiplexer](mux.md) `bq::mux`
(`<bq/format.hpp>`).

**Input**: a text Format reads at least contiguous, sized `char` ranges; JSON reads any
`input_range`. A `char[N]` loses its last element only when that element is `'\0'`. A binary
Format reads `std::byte`, `char`, `unsigned char` and `signed char` ranges, and reads arrays
whole. `std::istream&` and `std::streambuf&` are read to their end into one reused
thread-local buffer, then parsed as a view.

**Output**: any output range (the call returns the end iterator), `std::ostream&` or
`std::streambuf&` (4 KiB buffer, `sputn`). To append to a container, pass
`std::ranges::subrange(std::back_inserter(c), std::unreachable_sentinel)`; this output is
buffered. A container itself is an output range that starts at its `begin()`: the writer
overwrites its elements and fails with `sink_full` at its end, so an empty container fails at
once. No write flushes. A binary writer
writes the output range's byte element type, or `std::byte` when the iterator has none.

## Errors

Each Format has its own `read_errc` and `write_errc` in `bq::format::<name>`. Each code maps to
one shared condition in `bq::format::errc`, or to none:

| Condition | Format codes |
|---|---|
| `syntax` | `syntax`, `unexpected_end`, `trailing_data`, TOML `redefinition`, YAML `unknown_anchor`, `recursive_alias`, `invalid_merge`, bqz frame and block codes |
| `depth_limit` | `depth_limit` |
| `entry_limit` | `entry_limit` |
| `size_limit` | bqz `size_limit` |
| `invalid_text` | `invalid_text` (read and write) |
| `unsupported` | valid input the Profile cannot map: `unsupported_key`, `unsupported_encoding`, `multiple_documents`, XML `unsupported_entity`, bqz `unsupported_frame` |
| `invalid_value` | a Document the writer cannot express; `invalid_option`, a write option value that is not valid |
| `sink_full` | the Sink accepted no more output |

Error types: `bq::format::error { code, offset }` (binary readers), `text_read_error` (adds
`line` and `column`, from 1), `write_error` (adds `tree`, the failing node). `offset` is in bytes:
the input position on read, the bytes written on write.

## Limits

`max_depth` and `max_entries` have the same meaning wherever they apply; `0` means no limit. The
defaults depend on the Format's use:

| Tier | Formats | `max_depth` | `max_entries` |
|---|---|---|---|
| Barraquito | bqd, bqz | 64 | 4 Mi |
| Configuration | TOML, Unreal INI | 32 | 16 Ki |
| Text data | JSON, YAML, XML, CSV | 64 | 1 Mi |
| Binary data | CBOR, MessagePack, BSON, UBJSON | 64 | 4 Mi |

bqz also has `max_size` (decompressed bytes, default 4 Gi). CSV and Unreal INI have no
`max_depth`. Writers and the Document destructor have no depth limit: a Tree built in code deeper
than the stack allows still crashes.

## Common options

A write option that has the same meaning in more than one Format has the same name, type and
units in each. Each Format's doc lists which of these options it has, with its default, in its
Options table. The defaults give the output of a writer without options.

| Option | Type | Meaning |
|---|---|---|
| `indent` | size | spaces per nesting level |
| `line_width` | size | the content bytes of a line before a long string wraps; `0` = no wrap |
| `base64_line_width` | size | the length of a base64 line; a multiple of 4; `0` = one line |
| `text_limit` | size | Native only: a larger Payload is written as base64 or binary, not as text |
| `ascii` | bool | the output is pure ASCII |
| `line_ending` | `lf` or `crlf` | the line break that the writer adds |
| `final_newline` | bool | end the output with a `line_ending` |
| `flow_width` | size | write a short sequence on one line when it fits in this many bytes; `0` = never |

- **Units**: widths and limits count bytes, not characters or columns. `line_width` counts the
  content bytes of a line, without the indent and the quotes. This is different from the PyYAML
  `width`, which counts the full line. Settings take plain decimal numbers, with no suffix
  (`16384`, not `16K`).
- **`0`** means off or no limit for every size option, except `indent`, where `0` has the
  Format's own meaning (JSON: one line).
- **`ascii`**: the writer writes each non-ASCII code point with the Format's escape (YAML and
  TOML `\uXXXX` and `\UXXXXXXXX`, JSON `\uXXXX` with surrogate pairs, XML `&#xHHHH;`). Where the
  Format has no escape (for example a YAML tag or XML Interop raw text), the write fails with
  `invalid_value`. The writer never writes raw non-ASCII bytes when `ascii` is set.
- **`bool` options** are named so that `false` is the default. So `{}` and an empty Settings
  Sub-document give the same output.
- **Not valid values**: a value that the Format cannot use (for example YAML `indent = 0`, a
  `base64_line_width` that is not a multiple of 4, or a `line_width` smaller than one escape)
  fails the write with the Format's `write_errc::invalid_option` (condition `invalid_value`), at
  offset 0, before the writer writes a byte. The writer never changes the value to a valid one.
- **Profiles**: an option applies only where the Document does not decide the spelling. No
  option changes the Document that our reader reads back, and no option changes the Native
  grammar.
- **Settings**: each option is a key of the Format's Settings Sub-document, with the option's name
  (see [Settings](mux.md#settings)). Enum values are their names (`lf`, `crlf`). The shared enum is
  `bq::format::line_ending` (`<bq/format/line_ending.hpp>`).

### Flow sequences

`flow_width` (YAML and JSON) writes a sequence on one line, `[a, b, c]`, only when all of these
are true:

1. The sequence has no Payload, no tag and no anchor (Interop: a plain `$bq:[]` Descriptor). The
   Native `$items` sequence also stays in block style.
2. No element has Children. An Interop typed scalar has a `$bq:t` Child, so it stays in block
   style.
3. YAML: every element is written as a plain scalar. JSON: every element is written as a string
   (Native: text within `text_limit`).
4. The written `[…]`, with `, ` between elements and all escapes, is at most `flow_width` bytes.

Mappings and empty sequences (`[]`) do not change. A nested sequence can be in flow style inside a
block sequence. The writer rejects a sequence before it reads a Payload when it has more than
`flow_width / N` elements (N = 3 for YAML, `a, `; 4 for JSON, `"", `), and before each element
when the size so far plus the Payload size is more than `flow_width`. So a long sequence or a large
Payload costs no extra scan.

