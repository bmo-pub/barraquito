# TOML

`#include <bq/format/toml.hpp>`

- Object `bq::toml`, namespace `bq::format::toml`, Format name `"toml"`, extension `toml`.
- Profiles: `native` (default) and `interop`. Shared rules: [Formats](formats.md).

## Reading

- TOML 1.1 and one leading BOM.
- Scalars keep their exact token at any size and precision (`0x1F`, `1_000`,
  `9223372036854775808`, `07:32:00.123456789`). There is no size error and no truncation.
- A table defined in pieces or reopened has its Children in order of each Key's first appearance.
  Elements of an array of tables are in file order.
- Multi-line strings keep their bytes (CRLF stays CRLF).
- Ill-formed UTF-8 anywhere, a bad escape code point, or a UTF-16/32 BOM fails with
  `invalid_text`. A violation of TOML's table rules fails with `redefinition`, at the second
  definition.
- Keys that become equal after Marker escape removal (`"$x"` and `"$$x"`) fail with
  `redefinition`.

## Writing

Both Profiles write only text that TOML 1.0 accepts (no multi-line inline tables, no `\x` or `\e`,
seconds always written) and never a BOM. The default layout is below; the
[Options](#options) change it:

- **Strings**: basic `"…"`; multi-line basic `"""…"""` when the text has LF; CR always as `\r`;
  no literal strings. Strings and lines longer than 120 bytes wrap with the line-ending
  backslash, never before a space or tab, inside an escape or inside a UTF-8 character.
- **Keys**: bare when `[A-Za-z0-9_-]+`, else a quoted basic string. Never wrapped. No dotted keys
  outside header paths, unless Interop asks for them.
- **Tables**: in each table, the longest run of table-shaped Entries and table arrays at the end of
  its Children becomes `[header]` / `[[header]]` sections, recursively. Every earlier table-shaped
  Entry is a one-line inline table. A table whose Children are all sections writes no header line
  of its own (`[tool.ruff]`, not `[tool]` then `[tool.ruff]`).
- **Arrays** of scalars are one line when their raw size is at most 120 bytes and no element has
  LF; otherwise one element per line with a 2-space indent and a trailing comma.

## Native Profile

- **Root**: a root Payload is `"$" = "…"` as the first line; a list-shaped root is
  `"$items" = […]` or `[["$items"]]` sections; an empty root is an empty file.
- **Leaves**: an empty Entry is `""`; the reader reads `""`, `{}` and `[]` as an empty Entry.
- **Binary**: `{ "$b64" = "…" }`; base64 longer than 76 characters is a multi-line literal string
  with 76-character lines. Binary Keys are the quoted name `"$b64:…"`. Text limit 16 KiB
  (`text_limit`).
- Native writes every Payload as a string: `port = 8080` comes back as `port = "8080"`.

## Interop Profile

Types in `$bq:t`: `int`, `float`, `bool`, `datetime` (offset or local date-time; the token says
which), `date`, `time`. Strings of any style are untyped. The writer checks each typed token with
the reader's lexer and fails with `invalid_value` otherwise. Its only change to a token is `:00`
for missing seconds.

Table style is the Container Descriptor's qualifier:

| TOML | Descriptor |
|---|---|
| `[a]` header table with Key–value pairs | none |
| `[a]` header table without Key–value pairs | `$bq:{[]}` |
| `a = { … }` inline table | `$bq:{}` |
| `a.b = …` dotted-key table | `$bq:{.}` |
| `a = [ … ]` inline array | `$bq:[]` |
| `[[a]]` array of tables | `$bq:[[]]` |

Unmarked mappings and implicit tables follow the writer's layout. A style that the content no
longer allows falls back to the layout; style never stops a write. A table defined in pieces is
one Key with all its Children and is written grouped.

The writer accepts the names above and `str`. Every other name, anchors, aliases, merge keys,
repeated Keys, and a root that is not an unmarked mapping fail with `invalid_value`; text that is
not UTF-8 fails with `invalid_text`.

## Options

Shared rules: [Common options](formats.md#common-options). The writer stays TOML 1.0 with every
option.

| Option | Side | Default | Meaning |
|---|---|---|---|
| `max_depth` | read | 32 | |
| `max_entries` | read | 16 Ki | |
| `line_width` | write | 120 | basic strings wrap after this many content bytes, and an array of scalars is one line when it fits in this many bytes with its Key; `0` = no wrap, and arrays are one line when possible. At least 6, or 10 with `ascii` (one escape) |
| `base64_line_width` | write | 76 | Native: the `'''` base64 line length; a multiple of 4; `0` = one line `"…"` |
| `text_limit` | write | 16384 | Native: a larger Payload is `{ "$b64" = … }`; `0` = no limit |
| `indent` | write | 2 | spaces before each element of a multi-line array; `0` is allowed |
| `multiline_arrays` | write | false | write each non-empty array with one element per line |
| `literal_strings` | write | false | write `'…'` when the text has no `'`, no LF and no control character but tab; `'''…'''` when the text has LF, no `'''`, no control character but tab and LF, and does not end with `'`. Other text stays basic. A literal string does not wrap, so it can be longer than `line_width`. Keys stay basic |
| `dotted_tables` | write | false | a table that is not a section (a scalar follows it) is written as `c.x = 1` lines, not `c = { x = 1 }`, recursively. Arrays of tables in that position stay inline |
| `ascii` | write | false | escape non-ASCII as `\uXXXX`/`\UXXXXXXXX` in strings and quoted Keys. Text with non-ASCII is never a literal string |
| `compact` | write | false | no spaces around `=` and after `,`: `k=v`, `[a,b]`, `{x=1}` |

For a string, `line_width` counts content bytes without the quotes; for an array, the whole line
from the Key, without the indent. An invalid write
option (a `base64_line_width` that is not a multiple of 4, a `line_width` below one escape) fails
with `invalid_option` at offset 0 before any byte.

In Interop, the table and array style that was read is kept: `dotted_tables` changes only
unmarked tables (no Descriptor), and only outside inline tables; a `$bq:{}` table stays inline.
An unmarked table written with dotted keys reads back as `$bq:{.}`. `multiline_arrays`, `indent`
and `line_width` change only the line layout of an inline array, so a `$bq:[]` array reads back
the same; an array of tables (`$bq:[[]]`) stays sections.

There is no `line_ending` option: multi-line strings keep raw line breaks, and the reader keeps
their bytes, so CRLF output reads back as different content. There is no `final_newline`: the
output already ends with LF.

## Errors

`read_errc`: `syntax`, `unexpected_end`, `depth_limit`, `entry_limit`, `invalid_text`,
`redefinition`.
`write_errc`: `sink_full`, `invalid_value`, `invalid_text`, `invalid_option`.
