# Integrate Barraquito into your build

Use this guide to add Barraquito to the build of your program. There are three ways:

| Way | Use it when |
|---|---|
| [Compile the sources](#compile-the-sources-in-your-build) | your build system must build everything, or you need other compiler flags |
| [Link the static library](#link-the-static-library) | you want the simplest setup |
| [Link the shared library](#link-the-shared-library) | a plugin host loads your code, for example an Unreal Engine module |

## Before you start

- You need a C++23 compiler: GCC, Clang or MSVC. See [Build reference](../reference/build.md#compilers).
- You provide only Boost 1.83 or later. Use the same Boost headers that Barraquito was built with.
- Expat, rapidyaml and lz4 are private to Barraquito. No public header includes them, and their
  symbols do not clash with your own copies.
- There is no install target, no pkg-config file and no CMake config file.

Get the dependencies into `build/dep/` once. You need Python 3.11 or later and SCons:

```sh
cd build
scons fetch
```

If your project uses [tinydep](https://github.com/bmo-pub/tinydep), it can install Barraquito as a
package. Add an entry like this to your manifest; the `deploy` command fetches Barraquito's own
dependencies into its `build/dep/`:

```toml
[barraquito]
fetch = "git clone --depth 1 --branch <tag> https://github.com/bmo-pub/barraquito ."
probe = "build/SConstruct"
deploy = "scons -C build fetch"
```

Then build with `scons -C <package folder>/build ...` from your build. Use only
`bin/<build_name>/` and `src/root/` of the package; the other folders can change.

## Compile the sources in your build

Compile every `.cpp` file under `src/root` with C++23, plus the private dependencies:

| Sources | Include paths and defines |
|---|---|
| all `src/root/**/*.cpp` | `src/root`, Boost; `BQ_FORMAT_<NAME>=1` or `0` for each Format (`BQD`, `BQZ`, `JSON`, `YAML`, `TOML`, `UE_INI`, `XML`, `CBOR`, `MSGPACK`, `BSON`, `UBJSON`, `CSV`); `registry.cpp` uses them |
| `src/root/bq/format/bqz/*.cpp` | also `build/dep/lz4/lib` (`lz4.cpp` compiles lz4 and xxHash into itself) |
| `src/root/bq/format/xml/*.cpp` | also `build/dep/expat/lib`; `XML_STATIC`; force-include `src/glue/expat_rename.h` |
| Expat, as C: `build/dep/expat/lib/xmlparse.c`, `xmlrole.c`, `xmltok.c`, `xcs.c`, and `random_getrandom.c` (Linux), `random_arc4random_buf.c` (macOS, BSD) or `random_rand_s.c` (Windows) | `src/glue` (for `expat_config.h`); `XML_STATIC`; force-include `src/glue/expat_rename.h` |
| `src/root/bq/format/yaml/*.cpp` and `src/glue/rapidyaml.cpp` | also `src/glue` and `build/dep/rapidyaml`; `RYML_USE_ASSERT=0` |

- To leave out a Format, do not compile its sources and set its `BQ_FORMAT_<NAME>` to `0`.
- With MSVC, also define `BOOST_ALL_NO_LIB`.
- `build/SConstruct` is the reference for the flags.

## Link the static library

1. Build the library:

   ```sh
   cd build
   scons toolchain=gcc variant=release library
   ```

2. Add `src/root` and Boost to your include path.
3. Link `bin/gcc-release/lib/libbarraquito.a` (`barraquito.lib` with MSVC). It holds the private
   dependencies, so you link nothing else:

   ```sh
   g++ -std=c++23 -O2 -I$BQ_ROOT/src/root -I$BOOST_ROOT main.cpp $BQ_ROOT/bin/gcc-release/lib/libbarraquito.a
   ```

   `BQ_ROOT` is the Barraquito source tree. `BOOST_ROOT` is the Boost folder that the library was
   built with: `build/dep/boost` after `scons fetch`, or the folder in `BQ_BOOST_ROOT`.

Use the same toolchain and standard library as the library build. With MSVC, also use the same
runtime: `/MD` for `msvc-release`, `/MDd` for `msvc-debug`.

## Link the shared library

1. Build with `link=shared`:

   ```sh
   cd build
   scons toolchain=gcc variant=release link=shared library
   ```

2. Define `BQ_SHARED_LINK` when you compile code that includes Barraquito headers.
3. Link the library in `bin/<build_name>-shared/lib`: `libbarraquito.so.0.1` on Linux,
   `barraquito.dll` with its import library `barraquito.lib` on Windows.

There is no ABI promise. The Linux soname changes with every version; rebuild your program on each
upgrade. The Windows DLL has no version in its name.

For an Unreal Engine module, use the shared library built with `toolchain=msvc variant=release`
(`/MD`).

## Check

Compile and run this program:

```cpp
#include <bq/doc.hpp>
#include <bq/format/json.hpp>
#include <iostream>

int main() {
    using namespace std::literals;
    using namespace bq::literals;
    std::cout << bq::json.read(R"({"ok":"yes"})"sv)->as<std::string>("ok"_loc) << '\n';
}
```

It prints `yes`.

If the link fails with an undefined symbol `bq_boost_<number>`, your Boost headers are not the
version that the library was built with. Barraquito's public types hold Boost.Intrusive and
Boost.Container types, so both sides must use the same Boost. Rebuild the library, or change your
include path.

## Related

- [Build reference](../reference/build.md)
- [Run the examples](../../src/examples/README.md)
