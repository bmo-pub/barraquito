# YAML

`#include <bq/format/yaml.hpp>` (needs rapidyaml; see [Build](#build))

- Object `bq::yaml`, namespace `bq::format::yaml`, Format name `"yaml"`, extensions `yaml`, `yml`.
- Profiles: `native` (default) and `interop`. Shared rules: [Formats](formats.md).

## Reading

- YAML 1.2.2 with the Core schema (`yes`, `on`, `0777` are strings). A `%YAML 1.1` directive is
  ignored.
- UTF-8 only, with BOM detection. A UTF-16 or UTF-32 input fails with `unsupported_encoding`.
- One document per input. Two or more fail with `multiple_documents`; an empty stream is an empty
  Document.
- A mapping or sequence used as a Key, or an anchor on a Key, fails with `unsupported_key`.
  Scalar Keys of any type (`200:`) are text Keys.
- rapidyaml's deviations apply: tabs after `:` are rejected, repeated keys are accepted.

## Native Profile

The common Native Forms with these YAML spellings:

- **Binary Payloads and Keys**: `!!binary`. A long value is a `!!binary |` literal block with
  `base64_line_width`-character lines. The reader also accepts `{$b64: …}`. Every other tag is dropped, and the
  node is read as it is.
- **Text limit**: `text_limit` (16 KiB). Long double-quoted scalars wrap at `line_width` content
  bytes with `\` continuations. The writer quotes every scalar that YAML 1.1 or Core would read as
  another type (see `plain_yaml11_words`). Text with line breaks is a literal block up to 16 KiB,
  in both Profiles.
- **Anchors and merge keys**: the reader expands an alias into a copy and applies a plain or
  `!!merge` `<<` whose value is a mapping, an alias to one, or a sequence of these. Keys written in
  the mapping win; among several merged mappings the first wins. Every copied Entry counts against
  `max_entries`. A bad merge value fails with `invalid_merge` (`{}` and `[]` are empty merges), and
  so does a mapping with both a merge key and a Marker Key. The writer never writes anchors.

## Interop Profile

- **Scalars**: the Payload is the text as read (`1`, `0x1F`, `~`). The tag goes in `$bq:t`, and a
  scalar's anchor in `$bq:a`.
- **Names**: the 15 names of the yaml.org type repository (`str`, `seq`, `map`, `null`, `bool`,
  `int`, `float`, `binary`, `timestamp`, `merge`, `set`, `omap`, `pairs`, `value`, `yaml`), bare;
  `bin` for decoded `!!binary`; `binary` for `!!binary` on text that is not valid base64 (kept
  undecoded); local tags (`!Ref`); verbatim tags (`!<uri>`). A `tag:yaml.org,2002:` name outside
  the repository reads as a verbatim tag. Implicit types are resolved by the Core schema
  (`int`, `float`, `bool`, `null`); a plain string has no `$bq:t`.
- **Containers**: the tag is the Descriptor's qualifier, the anchor follows `&`
  (`$bq:{}&base`, `$bq:[!Ref]`).
- **Aliases**: a value alias is the leaf `$bq:*name`; a Key alias is the Key `$bq:*name`. An alias
  refers to the closest preceding anchor of that name.
- **Merge keys**: plain `<<` and `!!merge <<` read as the Key `$bq:<<`; `"<<"` stays the Key `<<`.
- **Writer**: omits a tag only when the plain text reads back under Core as the same type. It
  fails with `invalid_value` on any other bare name (`num`, `datetime`, width names, CBOR tags,
  TOML table styles), on an alias with no preceding anchor or whose anchor is its ancestor, and on
  an invalid anchor name. Text that is not UTF-8 is written as `!!binary`.

## Dereferencing

`bq::format::yaml::dereference(doc, options)` turns an Interop Document into a plain one. It takes
the Document by value: aliases become copies of their dereferenced targets, merges apply as in the
Native reader, and anchors are removed. `max_depth` and `max_entries` count the result. Errors
(`dereference_errc`): `unknown_anchor`, `recursive_alias`, `unsupported_key`, `invalid_merge`,
`depth_limit`, `entry_limit`. Only Documents with `ordered_multimap` Children are accepted.

The `dereference` read option runs it inside an Interop `read`, with the read's `max_depth` and
`max_entries`. A failure returns the `dereference_errc` code in `read_error::code`, with `offset`,
`line` and `column` 0; the failing Entry is not returned (call `dereference` directly for it). The
option has no effect in Native, which always expands aliases, and for a Tree type whose Children
are not an `ordered_multimap`.

`bq::format::yaml::anchor` and `alias` read anchors and aliases.

## Options

Shared rules: [Common options](formats.md#common-options).

| Option | Side | Default | Meaning |
|---|---|---|---|
| `max_depth` | read | 64 | |
| `max_entries` | read | 1 Mi | |
| `dereference` | read | false | Interop: run `dereference` before `read` returns (see [Dereferencing](#dereferencing)). Native: no effect |
| `indent` | write | 2 | spaces per level; at least 1. After a `-` the step is at least 2, and the dash is padded to it (`-   a: 1`) |
| `indentless_sequences` | write | false | a sequence after a Key starts at the Key's column: `key:\n- a` |
| `line_width` | write | 120 | double-quoted scalars wrap after this many content bytes; `0` = no wrap. At least 6, or 10 with `ascii` (one escape) |
| `max_plain_size` | write | 128 | longer text is double-quoted; `0` = no limit. A plain Key longer than 1024 bytes is still an explicit `?` Key |
| `base64_line_width` | write | 76 | `!!binary` line length; a multiple of 4; `0` = one line |
| `text_limit` | write | 16384 | Native: a larger Payload is `!!binary`; `0` = no limit |
| `plain_yaml11_words` | write | false | write `y`, `n`, `yes`, `no`, `on`, `off` plain; a YAML 1.1 reader reads them as bools. `true`, `false` and `null` stay quoted |
| `ascii` | write | false | escape non-ASCII as `\uXXXX`/`\UXXXXXXXX`; text that needs an escape is double-quoted, not a literal block. Interop: a non-ASCII anchor name or tag fails with `invalid_value` |
| `line_ending` | write | `lf` | `lf` or `crlf`, also in literal blocks and `\` continuations. A YAML reader converts CRLF to LF in scalars, and the writer escapes `\r`, so the Document reads back the same |
| `flow_width` | write | 0 | write a sequence as `[a, b]` when every element is a plain scalar and the whole `[…]` fits in this many bytes; `0` = never. Interop: only a `$bq:[]` sequence without tag or anchor. See [Flow sequences](formats.md#flow-sequences) |

`line_width` counts content bytes without the indent and the quotes, unlike PyYAML `width`. An
invalid write option (`indent` 0, a `base64_line_width` that is not a multiple of 4, a `line_width`
below one escape) fails with `invalid_option` at offset 0 before any byte.

## Errors

`read_errc`: `syntax`, `unexpected_end`, `depth_limit`, `entry_limit`, `multiple_documents`,
`unsupported_key`, `unsupported_encoding`, `unknown_anchor`, `recursive_alias`, `invalid_merge`.
`write_errc`: `sink_full`, `invalid_value`, `invalid_option`. A failed `dereference` read option
returns a `dereference_errc` code.

## Build

The build looks for rapidyaml in `dep/rapidyaml`, then `BQ_RYML_ROOT`, and compiles it into
`barraquito` under private `bq_` names (see [dep/README.md](../dep/README.md#rapidyaml)). Without
it, the build prints a note and builds the library and tests without YAML. A program that uses
YAML needs no rapidyaml headers or library, and can link its own rapidyaml.
