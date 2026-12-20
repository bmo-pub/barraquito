# Barraquito

Barraquito is a C++23 library for one data type, the **Document**: a tree of text Keys and untyped
byte Payloads. The same Document holds configuration, messages and large binary arrays such as
meshes, images and simulation data.

```cpp
auto config = bq::mux.read(std::filesystem::path("app.json"));
int const port = config.as<int>("server/port"_loc);

auto const mesh = bq::bqd.view(bq::mapped_file("terrain.bqd")).value();
auto const positions = mesh.as<std::span<vec3 const>>("Streams/Vertices/Positions"_loc);   // no copy
```

- **One type for all data.** You do not need a DTO class or a serializer for each type.
- **Types are a separate layer.** Payloads are bytes. The code that reads a value states its type,
  and a Codec converts the bytes.
- **Binary data with no copies.** An array goes from a mapped file to the GPU with no copies, and
  its metadata stays in the same Document.
- **Many Formats.** Its own binary Formats (bqd, bqz) and JSON, YAML, TOML, XML, CBOR, MessagePack,
  UBJSON, BSON, CSV and Unreal INI. The `bqt` command-line tool converts between them.

## Build

You need a C++23 compiler (GCC, Clang or MSVC), Python 3.11 or later and SCons.

```sh
cd build
scons fetch                                 # once: get the dependencies into build/dep/
scons toolchain=gcc variant=release         # the tests and bqt
scons toolchain=gcc variant=release examples
```

Boost 1.83 or later is required. Expat, rapidyaml and lz4 are optional and private to the library.
To add Barraquito to your own build, see [Integrate Barraquito into your build](doc/how-to/integrate.md).

## Documentation

| You want to | Go to |
|---|---|
| learn Barraquito step by step | [Tutorials](doc/tutorials/README.md) |
| solve a specific task | [How-to guides](doc/how-to/README.md) |
| look up a type, function, option or Format rule | [Reference](doc/reference/README.md) |
| understand the design and its trade-offs | [Explanation](doc/explanation/README.md) |

Start at [the documentation home](doc/README.md) or with
[Tutorial 1: Your first Document](doc/tutorials/01-first-document.md). Coding agents: see
[Barraquito for coding agents](doc/agents.md).

## License

Barraquito is available under the [MIT License](LICENSE). Its dependencies have their own licenses:
Boost (BSL-1.0), Expat (MIT), rapidyaml (MIT) and lz4 (BSD-2-Clause). See
[Dependencies reference](doc/reference/dependencies.md).
