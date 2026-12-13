# Profiles: Native and Interop

This page explains why each Format has two sets of mapping rules, and how to choose between them.

## Two goals that conflict

A program that reads a JSON file can have one of two goals:

1. **Store Documents.** Any Document must survive a write and a read, with all its Keys, repeated
   Keys, binary Payloads and Payloads beside Children. The text must stay valid JSON, so other
   tools can read it.
2. **Edit third-party files.** A `package.json`, a Kubernetes YAML or a CBOR message must come
   back with the same types: `8080` stays a number, `true` stays a Boolean, a YAML anchor stays an
   anchor.

One mapping cannot do both. Goal 1 needs extra spellings in the text for what JSON cannot say.
Goal 2 must not add anything to the text, so it must keep the extra information in the Document.

A **Profile** is one Format's set of rules for one goal. **Native** serves goal 1, **Interop**
serves goal 2. The syntax is the same; only the mapping differs. So it is one Format with two
Profiles, not two Formats.

## Native: Markers in the text

The Native Profile spells what the Format cannot express with **Markers**, names that start with
`$`:

```json
{"$key": "item", "$items": ["a", "b"]}
{"Aabb": {"$b64": "AAAAAAAAAABc/3+/…"}}
{"$": "value", "unit": "m"}
```

Design choices:

- **No repeated names.** Most JSON tools keep only the last of two equal names, and YAML 1.2
  forbids them. Repeated Keys use `$key` + `$items` or `$pairs`.
- **One escape.** A Key that starts with `$` gets one more `$`. Only the first byte is checked, so
  ordinary Keys need no work.
- **Fit or Key.** A name that looks like a Marker but does not fit its Form is read as a Key. Valid
  input never fails because of a Marker: `$schema` stays a Key.
- **Text or binary by content.** A Payload that is not valid text, or is larger than `text_limit`
  (16 KiB for text Formats), is written as binary (`$b64`, or the Format's own bytes type).
  Configuration text such as certificates and queries stays readable.

The result: every Document survives every Native Profile, and also survives edits by tools such
as `jq`, as long as they keep the Markers. Third-party input reads fine, but types are lost:
`8080` and `"8080"` give the same Payload.

## Interop: Annotations in the Document

The Interop Profile keeps the text as it is and stores the extra information in the Document, as
**Annotations** with the prefix `$bq:`:

```text
port            Payload "8080"
└── $bq:t       Payload "num"
```

Design choices:

- **The natural shape stays.** The Payload holds the value, and the Annotation is a child.
  `as<int>("port"_loc)` works as on any Document. The cost is one extra Entry per typed scalar.
- **One prefix for all Formats.** `$bq:` is rare in real data. Text that starts with it gets one
  more `$` on read.
- **Each Format owns its names.** JSON has `num` and `bool`; YAML has `int`, `float` and tags. An
  Interop writer accepts only the names its own reader produces. So an Interop Document from JSON
  does not always write as Interop YAML: the types must be changed first.
- **Shapes the Format cannot express fail.** Interop JSON cannot write a Payload beside Children.
  It fails; it does not invent a spelling. Repeated Keys are written as repeated names, as the
  input had them.

## Which Profile to use

| Situation | Profile |
|---|---|
| Your program writes and reads its own files | Native (the default) |
| Configuration that people edit, where types do not matter | Native |
| Edit a third-party file and keep it as it was | Interop of that Format |
| Read a third-party file and use only the values | either; Native is simpler |
| Move a Document between two different Formats | Native |

CSV and Unreal INI have only Interop, because they cannot hold arbitrary Documents. bqd has only
Native, because it can hold any Document without Markers.

## Related

- [Profiles, Markers and Annotations reference](../reference/formats/profiles.md)
- [How to keep the types of a JSON, YAML or CBOR file](../how-to/formats/round-trip-interop.md)
