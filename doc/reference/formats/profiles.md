# Profiles, Markers and Annotations

The rules that map a Document to the serialized form of a Format. The rules that every Format
shares are on [Formats: common rules](common.md); the rules of one Format are on its own page.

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
  [Common options](common.md#common-options)): 16384 bytes for JSON, YAML, TOML and XML, and 4096 bytes for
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

