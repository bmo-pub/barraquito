# CSV

`#include <bq/format/csv.hpp>`

- Object `bq::csv`, namespace `bq::format::csv`, Format name `"csv"`, extension `csv`.
- One Profile, `interop`; `read` and `write` take no Profile tag. Shared rules:
  [Formats](formats.md).
- The Document holds no Annotations: the Format fixes the shape, and options choose the style.

## Shapes

The `header` option (read and write, default `true`) chooses the shape:

- **With a header**: the root's Children are rows with empty Keys; each row's Children are cells
  keyed by the header names. Repeated names are kept as repeated Keys. A missing trailing cell has
  no Entry. Extra cells get empty Keys after the keyed cells. A file with only a header reads as an
  empty root.
- **Without a header**: each row's Children are cells with empty Keys.

When writing with a header, the header is the union of the rows' Keys in first-seen order. A Key
that one row repeats n times gives n columns, and the nth Entry with a Key goes to the nth column
with that name. A row is written up to its last present column; gaps are empty cells.

## Reading

- `separator` is one byte (default `,`). The quote is `"`, escaped by doubling. No comment lines,
  no trimming, no sniffing, no type inference.
- Records end at CR, LF or CRLF; bytes inside quoted fields stay as written. A bare quote in an
  unquoted field, and text after a closing quote, are literal bytes. An unterminated quoted field
  fails with `unexpected_end`. Blank lines are skipped.
- No UTF-8 check: bytes pass through, so Windows-1252 files round-trip. A UTF-8 BOM is stripped. A
  UTF-16 or UTF-32 BOM fails with `unsupported_encoding`.
- `max_entries` counts rows and cells.

## Writing

- `quoting = minimal` quotes cells that contain the separator, `"`, CR or LF; a single empty cell;
  and a first cell that starts with a BOM byte sequence. `all` quotes every cell.
- Every record ends with the line ending, also the last. No BOM.
- `invalid_value`: a Payload on the root or a row, a row with a non-empty Key, Children on a cell,
  a row with no cells, and a non-empty cell Key when `header = false`.
- A `separator` of `"`, CR or LF is a precondition violation (checked by `assert`).

Reading and then writing can change bytes (quoting, line endings, BOM, padded header names), but
not the Document.

## Options

| Option | Side | Default |
|---|---|---|
| `header` | read, write | `true` |
| `separator` | read, write | `,` |
| `max_entries` | read | 1 Mi |
| `line_ending` | write | `crlf` (or `lf`) |
| `quoting` | write | `minimal` (or `all`) |

## Errors

`read_errc`: `unexpected_end`, `unsupported_encoding`, `entry_limit`.
`write_errc`: `sink_full`, `invalid_value`.
