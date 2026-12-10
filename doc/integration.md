# Using Barraquito in your project

You provide only Boost (1.83 or later; the same headers that Barraquito was built with). Expat,
rapidyaml and lz4 are private to Barraquito: no public header includes them, and their symbols do
not clash with your own copies. There is no install target and no pkg-config or CMake config file.

Get the dependencies first ([dep/README.md](../dep/README.md)):

```sh
python build/fetch.py
```

## S1: compile the sources in your own build

Compile every `.cpp` file under `src/root` with C++23 and `src/root` on the include path, plus the
private dependencies:

| Sources | Include paths and defines |
|---|---|
| all `src/root/**/*.cpp` | `src/root`, Boost; `BQ_FORMAT_<NAME>=1` or `0` for each Format (`BQD`, `BQZ`, `JSON`, `YAML`, `TOML`, `UE_INI`, `XML`, `CBOR`, `MSGPACK`, `BSON`, `UBJSON`, `CSV`); `registry.cpp` uses them |
| `src/root/bq/format/bqz/*.cpp` | also `dep/lz4/lib` (`lz4.cpp` compiles lz4 and xxHash into itself) |
| `src/root/bq/format/xml/*.cpp` | also `dep/expat/lib`; `XML_STATIC`; force-include `dep/expat_rename.h` |
| Expat, as C: `dep/expat/lib/xmlparse.c`, `xmlrole.c`, `xmltok.c`, `xcs.c`, and `random_getrandom.c` (Linux), `random_arc4random_buf.c` (macOS, BSD) or `random_rand_s.c` (Windows) | `dep` (for `expat_config.h`); `XML_STATIC`; force-include `dep/expat_rename.h` |
| `src/root/bq/format/yaml/*.cpp` and `dep/rapidyaml.cpp` | also `dep` and `dep/rapidyaml`; `RYML_USE_ASSERT=0` |

Leave out the sources of a Format that you do not build, and set its `BQ_FORMAT_<NAME>` to `0`.
With MSVC, also define `BOOST_ALL_NO_LIB`. `build/SConstruct` is the reference for the flags.

## S2: link the static library

Build the library:

```sh
cd build
scons toolchain=gcc variant=release library
```

Put `src/root` and Boost on your include path, and link `bin/<config>/lib/barraquito`
(`libbarraquito.a`, or `barraquito.lib` on MSVC). Use the same toolchain, standard library and,
on MSVC, the same runtime (`/MD` for `msvc-release`, `/MDd` for `msvc-debug`).

## S3: link the shared library

Build with `link=shared`:

```sh
cd build
scons toolchain=gcc variant=release link=shared library
```

Do as for S2, with these changes:

- Link the library in `bin/<config>-shared/lib`: `libbarraquito.so.0.1` on Linux,
  `barraquito.dll` with its import library `barraquito.lib` on Windows.
- Define `BQ_SHARED_LINK` when you compile code that includes Barraquito headers.
- There is no ABI promise. The Linux soname changes with every version
  (`libbarraquito.so.0.1`); rebuild your program on each upgrade. The Windows DLL has no version
  in its name.

Unreal Engine modules use S3 with `msvc-release` (`/MD`).

## Boost version check

Barraquito's public types hold Boost.Intrusive and Boost.Container types, so your program and the
library must use the same Boost. `bq/doc.hpp` refers to the symbol `bq_boost_<BOOST_VERSION>` of
your Boost headers, and the library defines it for its own. When the versions differ, the link
fails with that symbol name.
