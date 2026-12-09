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
seconds always written) and never a BOM. The layout is fixed:

- **Strings**: basic `"…"`; multi-line basic `"""…"""` when the text has LF; CR always as `\r`;
  never literal strings. Strings and lines longer than 120 bytes wrap with the line-ending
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
  with 76-character lines. Binary Keys are the quoted name `"$b64:…"`. Text limit 16 KiB.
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

| Option | Side | Default |
|---|---|---|
| `max_depth` | read | 32 |
| `max_entries` | read | 16 Ki |

The writer has no options.

## Errors

`read_errc`: `syntax`, `unexpected_end`, `depth_limit`, `entry_limit`, `invalid_text`,
`redefinition`.
`write_errc`: `sink_full`, `invalid_value`, `invalid_text`.
