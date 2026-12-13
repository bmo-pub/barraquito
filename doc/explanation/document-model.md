# The Document model

This page explains what a Barraquito Document is, why it has this shape, and what follows from
that shape.

## One shape for all data

A **Document** is a tree. Each node is an **Entry** with three parts:

- a **Key**: text, for example `server` or `Positions`;
- a **Payload**: a sequence of bytes with no type;
- **Children**: an ordered list of Entries.

Every Entry is itself a Document, called a **Sub-document**. Code that works on a whole Document
also works on any part of it.

The model takes ideas from three older models:

| Model | What Barraquito takes | What it changes |
|---|---|---|
| JSON | nesting, arrays as Entries with no names | no value types in the tree |
| XML | order, repeated names, a value beside child elements | no separate attributes or text nodes |
| Boost.PropertyTree | a Key, a value and Children in each node; repeated Keys | the value is bytes, not a string |

Because one shape holds all of these, the same Document can come from JSON, YAML, XML, TOML, CSV,
INI or a binary Format, and code that reads it does not care which.

## Keys

Keys are text and may repeat. Order is kept, so a list is Children with the same Key, or with
empty Keys. A JSON array is a list of Entries with empty Keys; a JSON object is a list of Entries
with unique Keys. The Document does not know the difference. Only the Format that writes it looks
at the Keys and chooses the spelling.

Lookup by Key is fast at any size. Small Children use a linear scan. Larger Children build a hash
index when they pass 16 Entries.

## Payloads are untyped bytes

A Payload has no run-time type. `8080` from JSON and `"8080"` from YAML give the same Payload: the
four bytes `8080`. The program gives the bytes a meaning when it reads them:

```cpp
doc.as<int>("server/port"_loc);          // parses text
doc.as<std::span<vec3 const>>(path);     // borrows raw bytes as an array
```

This has three effects:

1. **No conversion layer.** A Document read from a configuration file and a Document that holds
   a mesh are the same type. A program needs no DTO classes and no serialization code per type.
2. **Binary data is direct.** A Payload can hold a whole vertex array as raw bytes. Reading it as
   `std::span<vec3 const>` copies nothing. See [Binary data from end to end](binary-data-end-to-end.md).
3. **The type moves to the reader.** The code that reads a value states the type it expects, and
   a [Codec](codecs.md) checks and converts the bytes. A wrong type is a conversion error at that
   place, not a hidden mismatch elsewhere.

The cost: a Document read from JSON with the default Profile does not remember that `8080` was a
number and `true` a Boolean. When a program must write the same types back, it uses the Interop
Profile, which stores the types as ordinary Entries. See [Profiles](profiles.md).

## A value beside Children

Any Entry can have a Payload and Children at the same time. XML needs this (an element with text
and attributes), and so does metadata on a value (a unit on a measurement). Formats that cannot
spell it, such as JSON, use a Marker such as `"$"` in their Native Profile.

## One concept, several C++ types

"Document" names the model. Several C++ types implement it:

| Type | Use |
|---|---|
| `bq::doc` | the default: owns its memory through normal allocations |
| `bq::pmr::doc` | the same, with a polymorphic allocator, for arenas |
| `bq::doc_view` | read-only, built over bqd bytes with no copies |

They convert into each other with an explicit constructor, and the same Paths, Codecs and Format
writers work on all of them. All three are [`bq::tree`](tree-architecture.md) instances with
different containers.

## The word "document"

Barraquito uses "document" only for the Document model. Serialized data is *input*, *output*,
*text* or *bytes*.

## Related

- [Reference: `bq::doc`](../reference/api/doc.md)
- [Glossary](../reference/glossary.md)
