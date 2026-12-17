# Why Barraquito

This page explains what problem Barraquito solves, the three design decisions behind it, and when
you should use something else.

## The problem

A typical program holds data of many kinds, and each kind gets its own representation:

| Data | Usual representation |
|---|---|
| configuration | a JSON or YAML DOM, then copied into structs |
| network messages | structs, one serializer per message type |
| meshes, images, simulation fields | a custom binary layout, often with a JSON sidecar for metadata |
| metadata on any of these | one more file, or one more field in one more struct |

Each kind needs its own types, its own read and write code, and its own glue at every boundary. A
large array is often copied at each of those boundaries. When you add a new kind of data, you
write all of this code again.

## The idea

Barraquito uses one data type for all of these: the **Document**. A Document is a tree of Entries.
Each Entry has a text Key, a Payload of untyped bytes, and Children.

```text
config                              message                              mesh
├── server                          ├── Route                            ├── Streams/Vertices
│   ├── host   "localhost"          │   ├── To     "viewer"              │   ├── Positions  786432 bytes
│   └── port   "8080"               │   └── Slot   "Shot"                │   └── Normals    786432 bytes
└── video/encoder                   └── Content                          ├── Topology/Faces
    ├── preset "faster"                 ├── Format "jpeg"                │   └── Indices    1560600 bytes
    └── tune   "animation"              └── Image  48213 bytes           └── Properties/Title "terrain"
```

The three trees have the same type. The same calls read, write, merge, convert, store and send
all of them.

## Three design decisions

### 1. Payloads have no type. Codecs add the type when you read.

A Payload is only bytes. The code that reads a value states the type it expects, and a
[Codec](codecs.md) converts the bytes:

```cpp
int const port = config.as<int>("server/port"_loc);
auto const positions = mesh.as<std::span<vec3 const>>("Streams/Vertices/Positions"_loc);
```

The type system is a separate layer, so the tree does not need a case for each data type:

- You do not need a DTO class or a serializer for each type. A struct with a Codec goes into a
  Document and comes back out. A struct with no Codec can go in as raw bytes.
- The same code moves, merges and stores a port number, a string, a quaternion and a vertex
  array.
- A wrong type is an error at the place that reads it, not a mismatch that you find later in a
  different part of the program.

### 2. Every Entry is a value, a sequence and a dictionary at the same time

In JSON, a node is an object, an array or a scalar, and code must check which one it is before it
uses it. In a Barraquito Document, every Entry has all three parts:

- a **value**: its Payload;
- a **sequence**: its Children, in order;
- a **dictionary**: its Children, found by Key. Keys can repeat.

Because of this, application code has fewer branches. You read a value by its Path, and you get
it or the fallback. You can add metadata (a unit, a source, a version) to any value without a
change to its shape. A list grows from one item to many with no change to the code that reads
the first item. Every Entry is also a Document, so a function that takes a Document also takes
any part of one.

### 3. Large binary data is a first-class Payload

Barraquito was made to move large arrays together with their structure and metadata. A
`bq::flexarray` moves into a Payload without a copy. The bqd Format aligns Payloads in the file,
and `bq::bqd.view` reads a mapped file with no copies. A mesh goes from disk to the GPU with one
copy, the upload itself. See [Binary data from end to end](binary-data-end-to-end.md).

## Compared with familiar models

| Model | What is the same | What is different in Barraquito |
|---|---|---|
| JSON DOMs (nlohmann/json, Boost.JSON, RapidJSON) | nested objects and arrays; similar organization | no value types in the tree; binary data is native, not base64 text |
| XML | order, repeated names, a value beside Children | no separate attributes or text nodes: one kind of node |
| Boost.PropertyTree | a Key, a value and Children in each node; repeated Keys | the value is bytes, not a string; fast lookup at any size; binary Formats; zero-copy views |
| Schema-based serialization (protobuf, FlatBuffers) | binary, fast, typed access in code | no schema and no code generation; the tree describes itself and you can read it, merge it and convert it to text |

## How a system uses it

### At the system layer: a library of data types

A geometry library defines a mesh as a set of Paths, not as a class with a serializer:

```cpp
inline constexpr auto positions = "Streams/Vertices/Positions"_loc;
inline constexpr auto normals   = "Streams/Vertices/Normals"_loc;
inline constexpr auto indices   = "Topology/Faces/Indices"_loc;
inline constexpr auto aabb      = "Properties/Metrical/Aabb"_loc;
```

- Each importer (PLY, OBJ, a solver's output) produces the same Document. An algorithm reads the
  streams that it needs and adds new ones, such as tangents. It does not care which file the mesh
  came from.
- Math types (vectors, quaternions, matrices) have Codecs, so a transformation in the metadata is
  `mesh.as<quat>(rotation)`.
- An optional stream is only a missing Entry: `mesh.find(normals)`.
- A converter tool only selects a Format. The library does not need a converter for each pair of
  formats.

The same pattern works for raster images (planes, size, color space), simulation fields (a grid
and its parameters) and any other data that is "a few large arrays and some metadata".

### At the application layer: configuration, messages and assets

An application uses the same type everywhere:

- **Configuration.** The application loads defaults, merges the user file over them, and gives
  each component the Sub-document that it needs: `encoder.configure(config.at("video/encoder"_loc))`.
  Each component reads its settings with fallbacks:
  `config.as<std::string>("preset"_loc, "faster")`.
- **Messages.** A request or a response is a Document. It holds routing Entries, parameters and
  content. The content can be binary: a rendered image, a chunk of encoded video, a mesh
  snapshot. The receiver reads the parameters and borrows the binary content with no copies.
  Barraquito gives you the message format. Your transport carries the bqd bytes.
- **Containers.** A file with an image, its thumbnail and its metadata is a Document in bqd or
  bqz. A batch of simulation results is a Document too.
- **Patches.** The application merges metadata, user overrides and partial updates with one call,
  `merge`, for all kinds of data.

For example, a remote simulation service gets a scene Document, steps the simulation, and returns
one Document with the step count, a mesh snapshot for each body, and statistics. The client merges
the snapshot into its scene and reads the arrays in place. The same code would load the scene from
a file.

## What is in the box

| Part | What it does | Read more |
|---|---|---|
| Data structures | `bq::doc`, `bq::pmr::doc` for arenas, `bq::doc_view` (read-only, zero-copy), the generic `bq::tree` and `bq::assoc_tree` | [Tree architecture](tree-architecture.md) |
| Paths | compile-time and text addresses of Entries | [Paths and Locators](paths-and-locators.md) |
| Codecs | the type layer: scalars, strings, arrays, your structs | [Codecs](codecs.md) |
| Operations | merge, traversal, typed ranges over Children | [`bq::tree`](../reference/api/tree.md), [`bq::traversal`](../reference/api/traversal.md) |
| Own Formats | bqd (binary, aligned, zero-copy) and bqz (bqd compressed with LZ4, multi-threaded) | [The bqd and bqz Formats](bqd-and-bqz.md) |
| Interop Formats | JSON, YAML, TOML, XML, CBOR, MessagePack, UBJSON, BSON, CSV, Unreal INI | [How Formats are designed](formats.md) |
| `bqt` | convert, merge, select and edit Documents from the command line | [The bqt pipeline](bqt-pipeline.md) |

## When not to use Barraquito

- **You need a schema that is checked on the wire.** A Document has no schema. The checks are in
  the Codecs and the code that reads the data. If teams in different languages must agree on a
  contract that a tool checks, use a schema-based system.
- **You must keep JSON types exactly as they are.** By default, `8080` and `"8080"` give the same
  Payload. The Interop Profile keeps the types, but it adds Entries to the tree. If you only edit
  JSON in place, a JSON library is simpler. See [Profiles](profiles.md).
- **Your data is only tables or columns.** For analytics on columns, a columnar format is a better
  fit.

## Related

- [The Document model](document-model.md)
- [Binary data from end to end](binary-data-end-to-end.md)
- [Tutorial 1: Your first Document](../tutorials/01-first-document.md)
