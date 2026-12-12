# UBJSON

`#include <bq/format/ubjson.hpp>`

- Object `bq::ubjson`, namespace `bq::format::ubjson`, Format name `"ubjson"`, extensions `ubj`,
  `ubjson`.
- UBJSON Draft 12. Profiles: `native` (default) and `interop`. Shared rules:
  [Formats](formats.md).

## Reading

- **No-op `N`**: skipped at every value or key position of an untyped container, between a Key
  and its value, and before and after the root. It does not count toward `#`. `$N` fails with
  `syntax`. Writers never write `N`.
- **Zero-size elements**: `$Z`, `$T` and `$F` arrays have an empty body and are bounded only by
  `max_entries`. With `max_entries = 0`, an 11-byte input can ask for 2^62 Entries.
- Typed objects (`{$d#`) and arrays of `$S`, `$H`, `$Z`, `$T`, `$F`, `$[`, `${` read as ordinary
  containers with typed children.

## Native Profile

As [CBOR and MessagePack](cbor_msgpack.md#native-profile): Markers as text keys, `[$U#` byte
arrays for binary, and the same folding. Packed arrays other than `[$U#` fold to sequences of
decimal text.

## Interop Profile

| Value | `$bq:t` | Payload |
|---|---|---|
| Integer in the shortest marker (`i`, `U`, `I`, `l`, `L`, in this order) | `int` | decimal |
| Integer in another marker | `int8`, `uint8`, `int16`, `int32`, `int64` | decimal |
| `H` high-precision number | `highprec` | the text, checked against JSON number grammar |
| `C` char | `char` | one byte, 0–127 |
| Float | `float32`, `float64` | shortest text at that width |
| `T`, `F` | `bool` | `true` / `false` |
| `Z` | `null` | empty |
| `[$U#` | `bin` | the bytes |
| Packed array `[$X#n` of one fixed-width type | `[int8]`, `[int16]`, `[int32]`, `[int64]`, `[float32]`, `[float64]`, `[char]` | the elements' big-endian bytes |
| `S` string | none | the text, as bytes when it is not UTF-8 |

- `H` is the only way to write a value above 2^63−1; such values read back as `highprec`.
- `nan`, `inf` and `-inf` are written as IEEE bits in `d` or `D`.
- A packed array's Payload length must be a multiple of the width. A `[float32]` Payload is
  big-endian, so a Codec that views it as `span<float>` swaps bytes on little-endian hosts.
- Keys are always strings; there are no Typed Keys.
- Container style is not kept in the Document. The writer writes it from the `optimization` option.
  Lengths and counts are always written with the shortest integer.
- The writer fails with `invalid_value` on a value outside its width, `int` outside int64, an `H`
  Payload that is not a JSON number, a `char` that is not one byte in 0–127, and any name not
  listed above.

Output is byte-exact for input in one container style that the option expresses, with shortest
lengths and counts, no `N`, and typed containers only as packed arrays or `bin`.

## Options

| Option | Side | Default | Meaning |
|---|---|---|---|
| `max_depth` | read | 64 | |
| `max_entries` | read | 4 Mi | |
| `optimization` | write | `count` | `count` writes `[#n` / `{#n`; `none` writes end markers. Packed arrays and `bin` always have type and count. |
| `text_limit` | write | 4096 | Native: a larger Payload is a `[$U#` byte array; `0` = no limit. No effect in Interop |

## Errors

`read_errc`: `syntax`, `unexpected_end`, `trailing_data`, `depth_limit`, `entry_limit`.
`write_errc`: `sink_full`, `invalid_value`.
