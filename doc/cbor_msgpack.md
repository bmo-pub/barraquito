# CBOR and MessagePack

`#include <bq/format/cbor.hpp>`, `#include <bq/format/msgpack.hpp>`

- Objects `bq::cbor` and `bq::msgpack`, namespaces `bq::format::cbor` and `bq::format::msgpack`,
  Format names `"cbor"` and `"msgpack"`, extensions `cbor`; `msgpack`, `mpk`.
- Profiles: `native` (default) and `interop`. Shared rules: [Formats](formats.md).
- The two Formats share one engine, but they do not convert into each other: equal names are
  each Format's own.

## Native Profile

The common Native Forms as text map keys. The writer writes only text strings, byte strings,
arrays and maps; never numbers, booleans, null, tags or ext.

- **Binary**: a byte string replaces the `$b64` value, and a byte-string map key replaces the
  `$b64:` name. The reader also fits `{"$b64": …}` and `"$b64:…"`; the writer never writes them.
- **Text or binary**: a Payload of at most `text_limit` bytes (default 4096) that passes the text
  check (well-formed UTF-8, no controls other than `\b\t\n\f\r`) is a text string; any other
  Payload is a byte string. A Key that passes the text check is a text key at any length; any
  other Key is a byte-string key, unescaped.
- **Folding on read**: integers to decimal text (CBOR −2^64 included); floats to the shortest
  `std::to_chars` text at the source width (`float` for binary16 and binary32, `double` for
  binary64: `0.1`, `inf`, `-inf`, `nan`); `true`, `false`; other CBOR simple values to their
  number; `null`, `undefined`, `""`, `h''`, `{}` and `[]` to an empty Entry; text strings with
  invalid UTF-8 to their bytes.
- **Tags and ext on read**: dropped; the enclosed item is read as it is. A bignum (tags 2 and 3)
  becomes a binary Payload; an ext value becomes its data bytes.
- **Keys on read**: a scalar key folds to a text Key (`1` → `1`); a tag on a key is dropped. An
  array or map key fails with `unsupported_key`. Repeated keys are read in input order.

## Interop Profile

Payloads hold decimal or shortest text, never wire bytes, so Codecs can read them.

| Value | `$bq:t` | Payload |
|---|---|---|
| Integer in its shortest encoding | `int` | decimal |
| MessagePack integer in another encoding | `uint8`…`uint64`, `int8`…`int64` | decimal |
| CBOR integer in another encoding (major type 0 / 1) | `uint8`…`uint64` / `nint8`…`nint64` | decimal |
| CBOR bignum (tags 2, 3) up to about 4 KiB | `bignum` | decimal with sign |
| Float | `float16`, `float32`, `float64` | shortest text at that width |
| `true`, `false` | `bool` | `true` / `false` |
| `null`, `undefined` | `null`, `undefined` | empty |
| Other CBOR simple value | `simple` | decimal number |
| Byte string | `bin` | the bytes |
| Text string | none | the text, as bytes when it is not UTF-8 |

- **Tags and ext**: a CBOR tag or MessagePack ext type is a decimal `$bq:x` child (`1`, `55799`,
  `-1`); `$bq:t` names only the enclosed item. Nested tags on a scalar are several `$bq:x`
  children, outermost first. Tags on a container are the Descriptor's qualifier, `,`-separated,
  outermost first (`$bq:{55799}`, `$bq:[55799,258]`). A bignum above the size limit is `bin` with
  `$bq:x → 2` or `3`. CBOR typed arrays (tags 64–87) stay a tag on the byte string. MessagePack
  timestamps (ext −1) keep their raw bytes.
- **Typed Keys**: a non-text scalar Key is spelled `$bq:(type)payload`: `$bq:(int)1`,
  `$bq:(nint8)-5`, `$bq:(float64)1.5`, `$bq:(bool)true`, `$bq:(null)`, `$bq:(bin)` + raw bytes.
  Tags on Keys are dropped. Array and map Keys fail with `unsupported_key`.
- **Not kept**: indefinite lengths (written definite) and NaN payload bits. Output is byte-exact
  for input whose integers use the encodings above and whose floats and lengths are definite.
- **Writers**: a width name writes that width; a value that does not fit is `invalid_value`.
  Number Payloads must be decimal integers or `std::from_chars` floats (`inf`, `-inf`, `nan`).
  Both writers fail on any name not listed above (`float`, `num`, `timestamp`, …). MessagePack also
  fails on `float16`, `undefined`, `simple` and `bignum`, accepts at most one `$bq:x` in
  −128…127 and only with `$bq:t → bin`, and fails on tagged containers. CBOR fails on negative
  tag numbers.

## Options

| Option | Side | Default | Meaning |
|---|---|---|---|
| `max_depth` | read | 64 | |
| `max_entries` | read | 4 Mi | |
| `text_limit` | write | 4096 | Native: a larger Payload is a byte string; `0` = no limit. No effect in Interop |

## Errors

`read_errc`: `syntax`, `unexpected_end`, `trailing_data`, `depth_limit`, `entry_limit`,
`unsupported_key`.
`write_errc`: `sink_full`, `invalid_value`.
