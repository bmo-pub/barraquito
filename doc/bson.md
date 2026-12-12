# BSON

`#include <bq/format/bson.hpp>`

- Object `bq::bson`, namespace `bq::format::bson`, Format name `"bson"`, extension `bson`.
- BSON 1.1. Profiles: `native` (default) and `interop`. Shared rules: [Formats](formats.md).

## Common rules

- **Root**: must be a mapping. The writer fails with `invalid_value` on any other root.
- **Text**: strings, code, symbols, regex parts and keys must be well-formed UTF-8 in both
  Profiles. Ill-formed UTF-8 fails on read with `syntax` and on write with `invalid_text`.
- **NUL**: valid inside strings, code and symbols. Keys and regex parts are cstrings, so a NUL
  there fails on write with `invalid_value`.
- **Keys**: always strings; there are no Typed Keys. Repeated keys are read in input order and
  written back. Array keys are ignored on read and written as `0`, `1`, ….
- Sizes above 2^31−1 fail with `invalid_value` before any output is written.

## Native Profile

The common Native Forms as embedded documents, with BSON binary for binary Payloads. A Payload
of at most `text_limit` bytes that passes the text check is a string. Every scalar
folds to its Interop Payload text. `timestamp` and `regex` fold to the same mapping without the
Descriptor, `binData` to bytes without the subtype, `symbol` to text, and `null`, `undefined`,
`minKey`, `maxKey`, `dbPointer`, `javascriptWithScope` to an empty Entry.

## Interop Profile

Type names are the aliases of MongoDB's `$type` operator.

| Type | `$bq:t` | Payload |
|---|---|---|
| double | `double` | shortest binary64 text |
| string | none (`string` accepted on write) | the text |
| binary | `binData` | the bytes; subtype as decimal `$bq:x` (none for subtype 0) |
| undefined, null, min key, max key | `undefined`, `null`, `minKey`, `maxKey` | empty |
| ObjectId | `objectId` | 24 hex digits (lowercase on read, either case on write) |
| boolean | `bool` | `true` / `false`; another byte fails on read with `syntax` |
| UTC datetime | `date` | signed decimal milliseconds since the epoch |
| JavaScript, symbol | `javascript`, `symbol` | the text |
| int32, int64 | `int`, `long` | decimal, at any value |
| decimal128 | `decimal` | 32 lowercase hex digits of the 16 bytes in wire order |
| DBPointer, JavaScript with scope | `dbPointer`, `javascriptWithScope` | the raw value bytes |

- **Structural types**: a mapping whose Container Descriptor qualifier is the type name, with
  fixed Children in a fixed order:
  - `timestamp`: `$bq:{timestamp}` with `time` (seconds) and `increment`, each a decimal uint32.
  - `regex`: `$bq:{regex}` with `pattern` and `options`. The reader keeps options as read; the
    writer sorts them and allows only `i`, `m`, `s`, `u`, `x`.
  - The writer fails with `invalid_value` on a missing, extra, reordered or out-of-range child.
- **Binary subtypes** are opaque bytes, except old subtype 2, whose inner int32 length is dropped
  on read and written back. The writer accepts subtypes 0–255.
- **Deprecated types**: the writer writes `dbPointer` and `javascriptWithScope` verbatim after
  checking that their inner lengths match the Payload size.
- The writer accepts only the names above, `$bq:x` only on `binData`, and Descriptor qualifiers
  only `timestamp` and `regex`.

Output is byte-exact for every `canonical_bson` corpus case except NaN payloads.

## Options

| Option | Side | Default | Meaning |
|---|---|---|---|
| `max_depth` | read | 64 | |
| `max_entries` | read | 4 Mi | |
| `text_limit` | write | 4096 | Native: a larger Payload is binary subtype 0; `0` = no limit. No effect in Interop |

## Errors

`read_errc`: `syntax`, `unexpected_end`, `trailing_data`, `depth_limit`, `entry_limit`.
`write_errc`: `sink_full`, `invalid_value`, `invalid_text`.
