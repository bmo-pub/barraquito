# Choose a Format at run time

Use this guide when the Format is known only at run time: from a file name, a command-line option
or a network header.

## Detect the Format from a file name

```cpp
#include <bq/format.hpp>

bq::doc const config = bq::mux.read(std::filesystem::path(argv[1]));    // .json, .yml, .bqz, …
bq::mux.write(config, std::filesystem::path(argv[2]));
```

The Multiplexer uses the last extension of the file name, without case. It never looks at the
content. A name with no known extension fails with `bq::format::mux::errc::undetected_format`.

Only a `std::filesystem::path` names a file. A string is always content: `bq::mux.read("a.json")`
does not compile.

## Give the Format by name

```cpp
std::string const name = "toml";                               // for example from an option
std::string const text = bq::mux.write(config, bq::format::format_id(name));
```

For a fixed Format, use the constants in `bq::format::id`: `id::json`, `id::cbor`, …

## Read bytes or a stream

Bytes and streams have no name, so give the Format:

```cpp
bq::doc const message = bq::mux.read(payload_bytes, bq::format::id::msgpack);
bq::doc const piped = bq::mux.read(std::cin, bq::format::id::yaml);
```

## Choose the Profile

```cpp
bq::doc const typed = bq::mux.read(std::filesystem::path("app.json"), bq::format::id::detect,
                                   bq::profile::interop);
```

`{}` selects the default Profile of the Format. A Profile name from text works too:
`bq::format::profile_id("interop")`.

## Handle errors

Every Multiplexer call throws `bq::format::exception`. Its `what()` is a ready message:

```cpp
try {
    bq::doc const config = bq::mux.read(std::filesystem::path("missing.json"));
} catch (bq::format::exception const& error) {
    std::cerr << error.what() << '\n';   // missing.json: No such file or directory (json, native)
}
```

`error.error()` has the details: the code, the position, the Format and the Profile. Compare
`error.code()` with `bq::format::errc` conditions or `bq::format::mux::errc` codes.

## List the Formats of this build

```cpp
for (bq::format::mux::base const* format : bq::format::registry::get()) {
    std::cout << format->name() << '\n';
}
```

A build without lz4, rapidyaml or Expat has no bqz, YAML or XML. A call that names a missing Format
fails with `unknown_format`.

## Related

- [Multiplexer](../../reference/formats/mux.md)
- [Read and write a Format](read-write-a-format.md): the non-throwing API
