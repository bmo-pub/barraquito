# Barraquito documentation

Barraquito is a C++23 library for one data type, the **Document**: a tree of text Keys and
untyped byte Payloads. The same Document holds configuration, messages and large binary arrays
such as meshes, images and simulation data. Barraquito reads and writes it in its own binary
Formats (bqd, bqz) and in JSON, YAML, TOML, XML, CBOR, MessagePack, UBJSON, BSON, CSV and Unreal
INI. The `bqt` tool does the same from the command line.

```cpp
auto config = bq::mux.read(std::filesystem::path("app.json"));
int const port = config.as<int>("server/port"_loc);

auto const mesh = bq::bqd.view(bq::mapped_file("terrain.bqd")).value();
auto const positions = mesh.as<std::span<vec3 const>>("Streams/Vertices/Positions"_loc);   // no copy
```

## Why Barraquito

- **One type for all data.** Configuration, messages, metadata and large binary arrays are all
  Documents. You do not need a DTO class or a serializer for each type.
- **Types are a separate layer.** Payloads are bytes. The code that reads a value states its type,
  and a Codec converts the bytes. The same code moves, merges and stores any kind of data.
- **One simple node.** Every Entry is a value, a sequence and a dictionary at the same time, so
  code that reads it needs fewer branches.
- **Binary data with no copies.** An array goes from a mapped file to the GPU with no copies, and
  its metadata stays in the same Document.

Read more in [Why Barraquito](explanation/why-barraquito.md).

## Where to start

| You want to | Go to |
|---|---|
| learn Barraquito step by step | [Tutorials](tutorials/README.md) |
| solve a specific task | [How-to guides](how-to/README.md) |
| look up a type, function, option or Format rule | [Reference](reference/README.md) |
| understand the design and its trade-offs | [Explanation](explanation/README.md) |

New users: start with [Tutorial 1: Your first Document](tutorials/01-first-document.md). To add the
library to your build, see [Integrate Barraquito into your build](how-to/integrate.md).

## Examples

The programs in [`src/examples`](../src/examples/README.md) are complete and compile with
`scons examples`. The tutorials build them step by step.

## For AI coding agents

[Barraquito for coding agents](agents.md) lists the API rules and traps on one page.
[llms.txt](llms.txt) is an index of all pages for tools that read documentation.

## Terms

The documentation uses a fixed set of terms: Document, Entry, Key, Payload, Sub-document, Path,
Locator, Codec, Format, Profile and others. See the [Glossary](reference/glossary.md).
