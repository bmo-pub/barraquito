# Tutorial 1: Your first Document

In this tutorial, you build Barraquito, read a JSON configuration file into a Document, read and
change its values, layer a YAML file over it, and write the result as JSON and YAML.

You will learn:

- what a **Document** is: a tree of **Entries**, each with a text **Key** and a byte **Payload**;
- how to find a value with a **Locator** such as `"server/port"`;
- how to read and write typed values with `as<T>()` and `put()`;
- how to read and write any Format with the **Multiplexer** `bq::mux`.

The finished program is [`src/examples/config.cpp`](../../src/examples/config.cpp).

## Before you start

You need:

- a C++23 compiler: GCC 14, a recent Clang, or a recent MSVC;
- Python 3.11 or later and SCons;
- a copy of the Barraquito source tree.

This tutorial uses GCC on Linux. On another platform, change the compiler commands.

## Step 1: Build the library

From the root of the Barraquito source tree, get the dependencies and build the library:

```sh
cd build
scons fetch
scons toolchain=gcc variant=release library
cd ..
```

`scons fetch` downloads Boost, lz4, rapidyaml and Expat into `build/dep/`. SCons compiles the library into
`bin/gcc-release/lib/libbarraquito.a`. The first build takes a few minutes.

Set two variables: one points to the source tree, and one to the Boost headers that the library
was built with. The next steps use them:

```sh
export BQ_ROOT=$PWD
export BOOST_ROOT=$BQ_ROOT/build/dep/boost
```

## Step 2: Make the input files

Make a new empty directory for your work, and go into it:

```sh
mkdir ~/bq-tutorial
cd ~/bq-tutorial
```

Make a file `app.json` with this content:

```json
{
  "name": "viewer",
  "server": {
    "host": "localhost",
    "port": 8080
  },
  "plugins": ["mesh", "image"]
}
```

## Step 3: Read the file and print two values

Make a file `config.cpp`:

```cpp
#include <bq/doc.hpp>
#include <bq/format.hpp>

#include <filesystem>
#include <iostream>
#include <string>

int main() {
    using namespace bq::literals;

    bq::doc config = bq::mux.read(std::filesystem::path("app.json"));

    std::string const host = config.as<std::string>("server/host"_loc);
    int const port = config.as<int>("server/port"_loc);
    std::cout << "server: " << host << ':' << port << '\n';
}
```

Compile and run it:

```sh
g++ -std=c++23 -O2 -I$BQ_ROOT/src/root -I$BOOST_ROOT config.cpp \
    $BQ_ROOT/bin/gcc-release/lib/libbarraquito.a -o config
./config
```

The output is:

```text
server: localhost:8080
```

What happened:

- `bq::mux.read` saw the extension `.json` and read the file with the JSON Format. The result is a
  `bq::doc`, a **Document**.
- `"server/host"_loc` is a **Locator**: text that leads from the root through the Entry with the
  Key `server` to its Entry with the Key `host`.
- `as<std::string>` and `as<int>` read the Payload of that Entry as a string and as a number.

The Payload of `port` is not an `int` in memory. It is the bytes `8080`, as text. A Payload has no
type. `as<int>()` gives the bytes a meaning when you read them.

## Step 4: See what happens when a value is wrong

Add these lines at the end of `main`:

```cpp
    try {
        int const timeout = config.as<int>("server/timeout"_loc);
        std::cout << "timeout: " << timeout << '\n';
    } catch (std::exception const& error) {
        std::cout << error.what() << '\n';
    }
```

Compile and run again. The output now has one more line:

```text
server: localhost:8080
bq::resolution_error: missing at depth 1
```

There is no Entry `timeout`. The Locator stops at depth 1, below `server`.

Now remove the `try` block. Programs often have a default value instead. Add this line:

```cpp
    int const workers = config.as<int>("server/workers"_loc, 4);
    std::cout << "workers: " << workers << '\n';
```

The second argument is a **fallback**. When the Entry is missing, or its Payload is not a number,
`as` returns the fallback and does not throw. The output ends with `workers: 4`.

## Step 5: Visit a list

The `plugins` array of the JSON file is an Entry with two child Entries. Their Keys are empty.
Visit them in order. Add `#include <ranges>` at the top, and these lines to `main`:

```cpp
    for (bq::doc const& plugin : config.children("plugins"_loc) | std::views::values) {
        std::cout << "plugin: " << plugin.as<std::string>() << '\n';
    }
```

`children(path)` gives the Children of the Entry at the Path. Each element is a pair of a Key and a
Document, so `std::views::values` gives the child Documents. Each child is a Document too: you call
`as` on it directly.

The output now has:

```text
plugin: mesh
plugin: image
```

## Step 6: Change the Document

Add these lines to `main`:

```cpp
    config.put("server/workers"_loc, workers);
    config.put("plugins"_loc / bq::append(), "audio");
```

- `put(path, value)` writes the value into the Payload at the Path. It creates the Entries that are
  missing, so `server/workers` is created.
- `bq::append()` is a **Segment** that always creates a new Entry at the end. Here it adds a third
  plugin. You combine Segments and Locators with `/`.

## Step 7: Layer a second file over the first

Make a file `override.yaml`:

```yaml
server:
  port: 9090
log:
  level: debug
```

Add these lines to `main`:

```cpp
    config.merge(bq::mux.read(std::filesystem::path("override.yaml")));
    std::cout << "port after merge: " << config.as<int>("server/port"_loc) << '\n';
```

`merge` combines the YAML Document into `config` Key by Key. Values that both files have
(`server/port`) take the new value. Entries that only `app.json` has (`server/host`, `name`) stay.
Entries that only `override.yaml` has (`log`) are added. The YAML and JSON Documents are the same
type: the Format does not matter after the read.

## Step 8: Write the result

Add these lines to `main`:

```cpp
    bq::mux.write(config, std::filesystem::path("app.out.json"));
    bq::mux.write(config, std::filesystem::path("app.out.yaml"));
```

Compile and run the program. The full output is:

```text
server: localhost:8080
workers: 4
plugin: mesh
plugin: image
port after merge: 9090
```

Look at `app.out.yaml`:

```yaml
name: viewer
server:
  host: localhost
  port: "9090"
  workers: "4"
plugins:
  - mesh
  - image
  - audio
log:
  level: debug
```

The port and the worker count are now quoted strings. The default **Profile** of each Format, the
**Native Profile**, keeps the values of the input but not their types: a Payload is bytes, so
`9090` and `"9090"` become the same Document. To keep the types of a JSON or YAML file, read and
write it with the **Interop Profile**. See
[Keep the types of a JSON, YAML or CBOR file](../how-to/formats/round-trip-interop.md).

`app.out.json` has the same content on one line. To indent it, see
[Configure a Format](../how-to/formats/read-write-a-format.md#configure-a-format).

## What you learned

- A Document is a tree of Entries. Each Entry has a Key, a Payload of bytes, and its own Children.
- Locators (`"server/port"_loc`) and Segments (`bq::append()`) select Entries.
- `as<T>()` reads a Payload as a type, with an exception, a fallback or `std::nullopt` on failure.
  `put()` writes it and creates missing Entries.
- `merge` combines Documents from any Formats.
- `bq::mux` reads and writes files in any Format, and selects the Format from the extension.

## Next steps

- [Tutorial 2: Model a triangle mesh](02-mesh-document.md) puts large binary arrays into a Document.
- [Paths](../reference/api/path.md) lists every Segment and the Locator syntax.
- [The Barraquito Document model](../explanation/document-model.md) explains why Payloads have no
  type.
