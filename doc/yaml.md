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
  76-character lines. The reader also accepts `{$b64: …}`. Every other tag is dropped, and the
  node is read as it is.
- **Text limit** 16 KiB. Long double-quoted scalars wrap at 120 content bytes with `\`
  continuations. The writer quotes every scalar that YAML 1.1 or Core would read as another type.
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

`bq::format::yaml::anchor` and `alias` read anchors and aliases.

## Options

| Option | Side | Default |
|---|---|---|
| `max_depth` | read | 64 |
| `max_entries` | read | 1 Mi |

The writer has no options.

## Errors

`read_errc`: `syntax`, `unexpected_end`, `depth_limit`, `entry_limit`, `multiple_documents`,
`unsupported_key`, `unsupported_encoding`, `unknown_anchor`, `recursive_alias`, `invalid_merge`.
`write_errc`: `sink_full`, `invalid_value`.

## Build

The build looks for rapidyaml in `dep/rapidyaml`, then `BQ_RYML_ROOT`, and compiles it into
`barraquito` under private `bq_` names (see [dep/README.md](../dep/README.md#rapidyaml)). Without
it, the build prints a note and builds the library and tests without YAML. A program that uses
YAML needs no rapidyaml headers or library, and can link its own rapidyaml.
