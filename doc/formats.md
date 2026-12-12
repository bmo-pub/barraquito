# Formats

A **Format** reads serialized input into a Document and writes a Document back. This page holds
the rules that every Format shares. Each Format's page holds its own rules:
[bqd](bqd.md), [bqz](bqz.md), [JSON](json.md), [YAML](yaml.md), [TOML](toml.md),
[CBOR and MessagePack](cbor_msgpack.md), [UBJSON](ubjson.md), [BSON](bson.md), [XML](xml.md),
[CSV](csv.md), [Unreal INI](ue_ini.md).

```cpp
#include <bq/format/json.hpp>

auto doc = bq::json.read(R"({"a": "1"})"sv);                     // std::expected<bq::doc, …>
auto typed = bq::json.read(text, bq::profile::interop, {.max_depth = 8});
std::string out;
bq::json.write(*doc, std::back_inserter(out));
```

## Format objects

Each Format is an object in `bq` (`bq::json`, `bq::yaml`, …) of type
`bq::format::frontend<bq::format::<name>::backend>`, in `<bq/format/<name>.hpp>`. The frontend has
the same members for every Format:

- `read<Tree = bq::doc>(input[, profile][, options][, allocator])`
- `write(tree, output[, profile][, options])`
- the aliases `read_options`, `write_options`, `read_error`, `write_error`, `read_errc`,
  `write_errc` and `profiles`.

`read` and `write` return `std::expected` and never throw, except allocator exceptions. For a
throwing API that selects the Format at run time, use the Multiplexer `bq::mux`
(`<bq/format.hpp>`).

**Input**: a text Format reads at least contiguous, sized `char` ranges; JSON reads any
`input_range`. A `char[N]` loses its last element only when that element is `'\0'`. A binary
Format reads `std::byte`, `char`, `unsigned char` and `signed char` ranges, and reads arrays
whole. `std::istream&` and `std::streambuf&` are read to their end into one reused
thread-local buffer, then parsed as a view.

**Output**: any output range (the call returns the end iterator), a back inserter (buffered),
`std::ostream&` or `std::streambuf&` (4 KiB buffer, `sputn`). No write flushes. A binary writer
writes the output range's byte element type, or `std::byte` when the iterator has none.

## Profiles

A **Profile** is one Format's set of rules that maps Documents to the Format's serialized form.
Two purposes exist, with the shared tags `bq::profile::native` and `bq::profile::interop`:

- **Native**: writes every Document and reads it back unchanged. It uses
  [Markers](#native-markers-and-forms) for what the Format cannot spell. Reading third-party
  input keeps values but loses their types.
- **Interop**: reads the Format's input so that it writes back with the same value types and
  structure. Types, tags and references are kept in the Document as
  [Annotations](#interop-annotations). A Document whose shape the Format cannot express fails to
  write.

A Format has Native, Interop, or both. The default is Native when the Format has it. CSV and
Unreal INI have only Interop and take no Profile tag. Nothing is promised about reading another
Profile's output, and the writing Profile is never detected.

An Interop writer accepts only the type names and qualifiers that its own reader produces.
`$bq:t → str` means untyped text in every Interop writer. Formats do not translate names between
each other: equal names (`int`, `null`, `bin`) are each Format's own.

## Native Markers and Forms

A **Marker** is a reserved name that starts with `$`. A Native writer adds one `$` before a Key
that starts with `$`; a reader removes one `$` from a name that starts with `$$`. A `$` after the
first byte is literal. A **Form** is a Native construct built from Markers.

| Form | Spelling (JSON shown) |
|---|---|
| Text Payload | a string |
| Binary Payload | `{"$b64": "…"}`, or the Format's native bytes |
| Binary Key | the name `$b64:` + base64 of the Key |
| Payload beside Children | the member `"$": p` |
| Children whose Keys are all empty, and an empty Payload | an array `[t1, t2]` |
| Children with unique Keys | an object `{"$": p, "a": t1, "b": t2}` |
| Two or more Entries, all with one Key | `{"$": p, "$key": k, "$items": [t1, t2]}` (`$key` omitted for the empty Key) |
| Any other Children | `{"$": p, "$pairs": [{"a": t1}, {"b": t2}, {"a": t3}]}` |

The first Children rule that applies wins. Writers emit `$`, `$key`, then `$items` or `$pairs`;
readers accept any order.

- **Text or binary**: a Payload that is larger than the Format's text limit, or that fails the
  Format's text check, is binary. The text limit is the write option `text_limit` (see
  [Common options](#common-options)): 16384 bytes for JSON, YAML, TOML and XML, and 4096 bytes for
  CBOR, MessagePack, UBJSON and BSON. Keys have no limit.
- **Fitting**: only `$`, `$b64`, `$key`, `$items`, `$pairs` and `$b64:…` are Marker candidates
  (`$schema` is a Key). A candidate that does not fit its Form is read as a Key, so valid input
  never fails because of a Marker.
- **base64**: RFC 4648, standard alphabet. Writers write it without padding and white space.
  Readers ignore space, tab, CR and LF and accept missing padding.
- **Format additions and substitutions**: a Format may spell a Form with its own construct of
  the same meaning (CBOR byte strings, YAML `!!binary`, TOML `[["$items"]]` sections). XML uses
  `bq:` names instead of `$` (see [XML](xml.md)).

## Interop Annotations

An **Annotation** is Interop content in a Document that starts with the prefix `$bq:`. It keeps
what the input spells beyond values. Text of the form `$`ⁿ`bq:…` (n ≥ 1) in a Key or string
Payload gets one more `$` on read; the writer removes one when n ≥ 2. Other text, including
`$schema`, is not changed.

The byte after `$bq:` selects the kind:

| Byte | Kind | Syntax | Position |
|---|---|---|---|
| `a`–`z` | **Attribute** | `$bq:` + `[a-z]+` | Key of a child whose Payload describes its parent |
| `[`, `{` | **Container Descriptor** | `$bq:[qualifier]&anchor`, `$bq:{qualifier}&anchor` | Payload of a sequence or mapping |
| `(` | **Typed Value** | `$bq:(type)payload` | Key (other positions reserved) |
| `*` | **Alias** | `$bq:*name` | Payload or Key |
| `<` | Merge Key (YAML) | `$bq:<<` | Key |

- **Attributes**: `t` (type), `a` (anchor), `x` (tag or ext type; the only one that may repeat).
  A Tree whose Children are all Attributes is a scalar. A plain string has no Attributes.
- **Container Descriptor**: the qualifier (possibly empty) runs to the last `]` or `}` of the
  kind; the rest is empty or `&` + anchor name. Anchor names never contain `[]{},` or white space.
  Each Format owns the qualifier's meaning: a YAML tag, a TOML table style, a CBOR tag list, a BSON
  type. Sequence elements have empty Keys. A sequence always has a Descriptor; a mapping has one
  when it is empty, qualified or anchored.
- **Typed Value**: the type runs to the first `)`.
- Every other start byte is reserved. A writer fails with `invalid_value` on an unknown or
  misplaced Annotation.

`<bq/format/annotation.hpp>` has the read helpers: `bq::annotation::kind`, `qualifier`, `escaped`
and `unescaped`. Raw `put` takes Document spelling: pass untrusted text through
`bq::annotation::escaped`.

## Errors

Each Format has its own `read_errc` and `write_errc` in `bq::format::<name>`. Each code maps to
one shared condition in `bq::format::errc`, or to none:

| Condition | Format codes |
|---|---|
| `syntax` | `syntax`, `unexpected_end`, `trailing_data`, TOML `redefinition`, YAML `unknown_anchor`, `recursive_alias`, `invalid_merge`, bqz frame and block codes |
| `depth_limit` | `depth_limit` |
| `entry_limit` | `entry_limit` |
| `size_limit` | bqz `size_limit` |
| `invalid_text` | `invalid_text` (read and write) |
| `unsupported` | valid input the Profile cannot map: `unsupported_key`, `unsupported_encoding`, `multiple_documents`, XML `unsupported_entity`, bqz `unsupported_frame` |
| `invalid_value` | a Document the writer cannot express; `invalid_option`, a write option value that is not valid |
| `sink_full` | the Sink accepted no more output |

Error types: `bq::format::error { code, offset }` (binary readers), `text_read_error` (adds
`line` and `column`, from 1), `write_error` (adds `tree`, the failing node). `offset` is in bytes:
the input position on read, the bytes written on write.

## Limits

`max_depth` and `max_entries` have the same meaning wherever they apply; `0` means no limit. The
defaults depend on the Format's use:

| Tier | Formats | `max_depth` | `max_entries` |
|---|---|---|---|
| Barraquito | bqd, bqz | 64 | 4 Mi |
| Configuration | TOML, Unreal INI | 32 | 16 Ki |
| Text data | JSON, YAML, XML, CSV | 64 | 1 Mi |
| Binary data | CBOR, MessagePack, BSON, UBJSON | 64 | 4 Mi |

bqz also has `max_size` (decompressed bytes, default 4 Gi). CSV and Unreal INI have no
`max_depth`. Writers and the Document destructor have no depth limit: a Tree built in code deeper
than the stack allows still crashes.

## Common options

A write option that has the same meaning in more than one Format has the same name, type and
units in each. Each Format's doc lists which of these options it has, with its default, in its
Options table. The defaults give the output of a writer without options.

| Option | Type | Meaning |
|---|---|---|
| `indent` | size | spaces per nesting level |
| `line_width` | size | the content bytes of a line before a long string wraps; `0` = no wrap |
| `base64_line_width` | size | the length of a base64 line; a multiple of 4; `0` = one line |
| `text_limit` | size | Native only: a larger Payload is written as base64 or binary, not as text |
| `ascii` | bool | the output is pure ASCII |
| `line_ending` | `lf` or `crlf` | the line break that the writer adds |
| `final_newline` | bool | end the output with a `line_ending` |
| `flow_width` | size | write a short sequence on one line when it fits in this many bytes; `0` = never |

- **Units**: widths and limits count bytes, not characters or columns. `line_width` counts the
  content bytes of a line, without the indent and the quotes. This is different from the PyYAML
  `width`, which counts the full line. Settings take plain decimal numbers, with no suffix
  (`16384`, not `16K`).
- **`0`** means off or no limit for every size option, except `indent`, where `0` has the
  Format's own meaning (JSON: one line).
- **`ascii`**: the writer writes each non-ASCII code point with the Format's escape (YAML and
  TOML `\uXXXX` and `\UXXXXXXXX`, JSON `\uXXXX` with surrogate pairs, XML `&#xHHHH;`). Where the
  Format has no escape (for example a YAML tag or XML Interop raw text), the write fails with
  `invalid_value`. The writer never writes raw non-ASCII bytes when `ascii` is set.
- **`bool` options** are named so that `false` is the default. So `{}` and an empty Settings
  Sub-document give the same output.
- **Not valid values**: a value that the Format cannot use (for example YAML `indent = 0`, a
  `base64_line_width` that is not a multiple of 4, or a `line_width` smaller than one escape)
  fails the write with the Format's `write_errc::invalid_option` (condition `invalid_value`), at
  offset 0, before the writer writes a byte. The writer never changes the value to a valid one.
- **Profiles**: an option applies only where the Document does not decide the spelling. No
  option changes the Document that our reader reads back, and no option changes the Native
  grammar.
- **Settings**: each option is a key of the Format's Settings Sub-document, with the option's name
  (ADR 0026). Enum values are their names (`lf`, `crlf`). The shared enum is
  `bq::format::line_ending` (`<bq/format/line_ending.hpp>`).

### Flow sequences

`flow_width` (YAML and JSON) writes a sequence on one line, `[a, b, c]`, only when all of these
are true:

1. The sequence has no Payload, no tag and no anchor (Interop: a plain `$bq:[]` Descriptor). The
   Native `$items` sequence also stays in block style.
2. No element has Children. An Interop typed scalar has a `$bq:t` Child, so it stays in block
   style.
3. YAML: every element is written as a plain scalar. JSON: every element is written as a string
   (Native: text within `text_limit`).
4. The written `[…]`, with `, ` between elements and all escapes, is at most `flow_width` bytes.

Mappings and empty sequences (`[]`) do not change. A nested sequence can be in flow style inside a
block sequence. The writer rejects a sequence before it reads a Payload when it has more than
`flow_width / N` elements (N = 3 for YAML, `a, `; 4 for JSON, `"", `), and before each element
when the size so far plus the Payload size is more than `flow_width`. So a long sequence or a large
Payload costs no extra scan.

## Tests and corpora

Unit tests use only the public `read` and `write` and are self-contained. Optional third-party
corpora live in `dep/<name>` (fallback `<NAME>_ROOT`); without one, the corpus test is not built
and the build prints a note. `dep/README.md` records each corpus's version, license and sha256.
