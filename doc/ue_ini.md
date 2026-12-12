# Unreal INI

`#include <bq/format/ue_ini.hpp>`

- Object `bq::ue_ini`, namespace `bq::format::ue_ini`, Format name `"ue_ini"`, extension `ini`.
- One Profile, `interop`; `read` and `write` take no Profile tag. Shared rules:
  [Formats](formats.md).
- The dialect is the Unreal Engine's default config reader.

## Shape

Root → one Entry per section → one Entry per line, in line order. Each line's Payload is its
decoded value; lines have no Children. Lines are read as written: operators are not evaluated.

- **Sections**: repeated headers merge with ASCII case folding, and the section keeps its first
  spelling.
- **Keys**: the text before the first `=`, trimmed, with the packaging `~` and the operator
  character kept (`+Paths`, `~!Paths`). A line `=V` has an empty Key. Keys are compared exactly,
  so `doc["Section"]["Paths"]` does not find `+Paths` lines.
- **Skipped**: lines that start with `;` (including `;METADATA`), lines with no `=`, lines before
  the first header, and text after `//` comments.

## Values

Quoted values are decoded; "was quoted" is not kept. Each escape gives one UTF-16 unit cut to 16
bits (`\U` gives a full code point). Adjacent surrogates are joined, lone surrogates are stored as
WTF-8, and NUL is kept. The writer quotes by the engine's `ShouldExportQuotedString` rules, and
also where only an escape can spell a byte.

## Encodings

The reader accepts UTF-8 with or without a BOM, and UTF-16LE/BE with a BOM. It replaces ill-formed
UTF-8 with `?`, one for each bad sequence, as the engine does. The writer writes UTF-8 without a
BOM, with LF line endings (CRLF with `line_ending`), and without `;METADATA`.

## Writer errors

`invalid_value`: a Payload on the root or a section, Children on a line, and section names or Keys
that would not read back. `invalid_text`: ill-formed UTF-8.

## Options

| Option | Side | Default | Meaning |
|---|---|---|---|
| `max_entries` | read | 16 Ki | the most Entries; `0` = no limit |
| `line_ending` | write | `lf` | `lf` or `crlf`; ends every line |

## Errors

`read_errc`: `entry_limit`.
`write_errc`: `sink_full`, `invalid_value`, `invalid_text`.
