# XML

`#include <bq/format/xml.hpp>` (needs Expat; see [Build](#build))

- Object `bq::xml`, namespace `bq::format::xml`, Format name `"xml"`, extension `xml`.
- Profiles: `native` (default) and `interop`. Shared rules: [Formats](formats.md).

## Reading

- XML 1.0 well-formedness, non-validating. `version="1.1"` is read with XML 1.0 rules.
- Encodings: UTF-8, UTF-16, ISO-8859-1 and US-ASCII. Any other declared encoding fails with
  `unsupported_encoding`.
- External entities are never fetched.
- Namespaces in plain mode: names and `xmlns` attributes are kept as written, with no namespace
  checks.
- Expat's entity amplification guard is on, at its defaults (`entity_limit`).

## Mapping (both Profiles)

- The Document root is the XML document node; its Children hold the root element.
- An element is an Entry whose Key is the element name.
- **`@`**: the first child of an element. It holds the element's XML attributes in input order as
  leaf Entries, and is omitted when there are none.
- **`#`**: a text piece in mixed content. An element without child elements has its text as the
  Payload, also when it is only whitespace.
- `@`, `#` and the other XML-syntax Keys below are not XML Names, so they never collide with
  element names.

## Native Profile

- **Text**: in an element with child elements, each text piece that is not whitespace only is a
  `#` Entry in position; whitespace-only pieces are dropped. Text split only by comments, CDATA or
  PIs is one piece. References are decoded.
- **DTD**: internal entities are expanded and `<!ATTLIST>` defaults are added. A reference to an
  external or undeclared entity fails with `unsupported_entity`. The DOCTYPE, comments and PIs are
  skipped.
- **Markers** are element and attribute names with the prefix `bq:`. The writer declares
  `xmlns:bq="urn:barraquito"` on the root element only when it uses a Marker. The reader
  recognizes `bq:` names only when the root element declares exactly this; otherwise they are
  data. A `bq:` construct that does not fit is read as data.
  - `<bq:root>`: the Document root written as an element (its `@`, Payload and Children). Omitted
    when the root Payload is empty and the root has exactly one child written as an element.
  - `<bq:payload>`: a Payload beside Children, as the first child element.
  - `bq:enc="b64"`: the element's text is base64. Used for a Payload above `text_limit` (16 KiB), not valid
    UTF-8, or with characters that are not XML `Char`.
  - `<bq:key bq:name="…">` (or `bq:name64="…"` for a Key that is not valid text): an Entry whose Key
    is not an XML Name or starts with `bq:`.
- A `#` Entry is written as bare text only when the reader would read it back as the same `#`;
  otherwise it uses `<bq:key bq:name="#">`. The `@` Entry is written as XML attributes only when
  every child fits (no Children, text Payload, unique XML Name not starting with `bq:`); otherwise
  as `<bq:key bq:name="@">`.
- **Escaping**: in text, `&`, `<` and `>` always, and CR as `&#xD;`. Attribute values are quoted
  with `"` and escape `&`, `<`, `"`, TAB, LF and CR. Non-ASCII is raw UTF-8, or `&#xHHHH;` with
  `ascii`. With `ascii`, a Key that is a non-ASCII XML Name is written as
  `<bq:key bq:name="…">`, and an `@` Entry with such a name as `<bq:key bq:name="@">`. Native writes an XML declaration only with `declaration`.

## Interop Profile

The reader keeps text as written, so that the writer writes it back unchanged.

- **Raw text**: references, CDATA sections and CR/CRLF stay inline in the Payload. Interop
  Payloads are XML-escaped text; `bq::format::xml::escaped` converts plain text. XML attribute
  values also keep their references.
- **Mixed content**: every text piece is a `#` Entry in position, unless the `whitespace` option
  drops whitespace-only pieces.
- **DTD**: defaulted attributes are omitted and entity references are not expanded.
- **More XML-syntax Keys**, in position:
  - `!DOCTYPE`: in the Document root before the root element; the raw text between `<!DOCTYPE`
    and `>`. Written verbatim, not checked.
  - `!--`: a comment, in content or the Document root; the raw text between `<!--` and `-->`.
  - `?target`: a PI with its raw data as Payload; an empty PI has no Payload.
  - `?xml`: the XML declaration, the first Entry of the Document root. The reader removes an
    `encoding` that is not UTF-8.
- **Writer checks** (`invalid_value`): the root holds exactly one element besides prolog Entries,
  and only whitespace-only `#` Entries; Keys are XML Names or the Keys above; raw text has no `<`,
  every `&` starts a well-formed reference, only `Char`, `]]>` only closing CDATA; a comment has no
  `--` and no trailing `-`; a PI target is an XML Name and not `xml`, and the data has no `?>`;
  `encoding` is UTF-8; an attribute value does not hold both `"` and `'`. Ill-formed UTF-8 is
  `invalid_text`.
- **`ascii`**: Interop has no escape, because the reader keeps references as written: `&#xE9;`
  reads back as the Payload `&#xE9;`, not `é`. So with `ascii`, any non-ASCII byte in a Key or
  Payload fails with `invalid_value`.

## Layout (both Profiles)

With `indent = 0`, the writer writes no line ends. With more, it writes `line_ending` line ends
and indents each level, except inside elements with `#` children, inside leaf elements and inside a text
`<bq:payload>`. Elements with no Payload and no Children besides `@` are written as `<a/>`. Native
base64 wraps at `base64_line_width` (76) characters when `indent` is more than 0. `final_newline`
ends the output with one `line_ending`, after the last markup. An XML reader converts CRLF to LF, and
the writer escapes CR in text, so `crlf` reads back as the same Document. Interop read with `whitespace = drop`
and written with `indent` pretty-prints XML.

## Options

| Option | Side | Default | Meaning |
|---|---|---|---|
| `max_depth` | read | 64 | |
| `max_entries` | read | 1 Mi | |
| `whitespace` | read (Interop) | `keep` | `drop` removes whitespace-only text pieces |
| `comments` | read (Interop) | `keep` | `drop` removes comments |
| `indent` | write | 0 | spaces per level |
| `text_limit` | write | 16384 | Native: a larger Payload has `bq:enc="b64"`; `0` = no limit |
| `base64_line_width` | write | 76 | Native base64 line length, used only when `indent > 0`; a multiple of 4; `0` = one line |
| `declaration` | write | false | Native: write `<?xml version="1.0" encoding="UTF-8"?>` before the root element. Interop writes the `?xml` Entry, if any |
| `ascii` | write | false | Native: write non-ASCII as `&#xHHHH;` in text and attribute values (also `bq:name`); a non-ASCII element or attribute name is written in the `bq:key` form. Interop: any non-ASCII byte fails with `invalid_value` |
| `line_ending` | write | `lf` | `lf` or `crlf`; used when `indent > 0` or `final_newline` |
| `final_newline` | write | false | end the output with one `line_ending` |

Interop output with `indent > 0` or `final_newline` has whitespace-only text outside the elements
of the Document; read it with `whitespace = drop` to get the same Document back.

## Errors

`read_errc`: `syntax`, `unexpected_end`, `depth_limit`, `entry_limit`, `invalid_text`,
`unsupported_encoding`, `unsupported_entity`, `entity_limit` (no shared condition).
`write_errc`: `sink_full`, `invalid_value`, `invalid_text`, `invalid_option` (condition
`invalid_value`: a `base64_line_width` that is not a multiple of 4, at offset 0 before any byte).
The Native writer fails only with `sink_full`.

## Build

The build compiles Expat from `dep/expat`, then `BQ_EXPAT_ROOT`, into `barraquito` under private
`bq_` names (see [dep/README.md](../dep/README.md#expat)). Without it, the build prints a note and
builds the library and tests without XML. A program that uses XML needs no Expat headers or
library, and can link its own Expat.
