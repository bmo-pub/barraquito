# JSON

`#include <bq/format/json.hpp>`

- Object `bq::json`, namespace `bq::format::json`, Format name `"json"`, extension `json`.
- Profiles: `native` (default) and `interop`. Shared rules: [Formats](formats.md).

## Reading

The reader accepts JSON5 1.0.0 (<https://spec.json5.org/>) under every Profile. There is no strict
mode. RFC 8259 JSON is a subset, so it keeps its meaning.

- Every JSON5 addition: comments, trailing commas, single quotes, unquoted names, JSON5 numbers,
  `\xHH`, line continuations, JSON5 white space, raw control characters, U+2028 and U+2029.
- Unquoted names: `[A-Za-z$_]`, then also `[0-9]`. Any byte ≥ 0x80 that does not start JSON5
  white space is a name byte, stored without UTF-8 decoding.
- Double-quoted, single-quoted and unquoted names are equal after decoding. Marker rules apply to
  the decoded name.
- Number tokens are stored exactly as written (`0x1F`, `+.5`, `NaN`).
- Strings decode to WTF-8: lone surrogates from `\uXXXX` escapes are kept.

## Native Profile

The common Native Forms with JSON spelling. The text limit is the write option `text_limit`
(16 KiB). The writer writes strict RFC 8259 JSON.

## Interop Profile

Types are in `$bq:t`:

| Name | Meaning |
|---|---|
| `num` | a number; the Payload is the token as read |
| `bool` | `true` or `false` |
| `null` | `null`; empty Payload |
| none | a string |

Containers: arrays have the Descriptor `$bq:[]`; an empty object has `$bq:{}`. JSON has no
qualifier.

The writer accepts only `num`, `bool`, `null` and `str`. It checks `num` Payloads against the JSON5
number grammar and writes them as read. It writes WTF-8 lone surrogates as `\uXXXX` and fails with
`invalid_text` on other ill-formed UTF-8. With `ascii`, lone surrogates stay `\uXXXX` and every
other non-ASCII code point is escaped too.

## Options

| Option | Side | Default | Meaning |
|---|---|---|---|
| `max_depth` | read | 64 | |
| `max_entries` | read | 1 Mi | |
| `indent` | write | 0 | spaces per level; 0 writes no line ends |
| `text_limit` | write | 16384 | Native: a larger Payload is `{"$b64": …}`; `0` = no limit. No effect in Interop |
| `ascii` | write | false | escape non-ASCII in strings and names as `\uXXXX`, with surrogate pairs above the BMP. The output is pure ASCII |
| `final_newline` | write | false | end the output with one `line_ending` after the root value |
| `line_ending` | write | `lf` | `lf` or `crlf`; used when `indent > 0` or `final_newline`. Line breaks in strings are always escaped, so the Document reads back the same |
| `flow_width` | write | 0 | with `indent > 0`: write an array as `["a", "b"]` on one line when every element is a string and the whole `[…]` fits in this many bytes; `0` = never. See [Flow sequences](formats.md#flow-sequences) |

`{` and `[` stay on the line of their name. No JSON write option has an invalid value.

## Errors

`read_errc`: `syntax`, `unexpected_end`, `depth_limit`, `entry_limit`.
`write_errc`: `sink_full`, `invalid_value`, `invalid_text`.
