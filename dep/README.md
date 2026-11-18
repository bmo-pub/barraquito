# Dependencies

Optional location for third-party libraries.

## Boost

The build looks for Boost in this order and prints which one it used:

1. `dep/boost` — an unpacked Boost release (so that `dep/boost/boost/version.hpp` exists)
2. the `BOOST_ROOT` environment variable
3. the compiler's default include paths

Only header-only Boost libraries are used, so no Boost build step is needed.

## rapidyaml

The YAML Format uses [rapidyaml](https://github.com/biojppm/rapidyaml). It is optional. Without
it, the build prints a note and skips the YAML library, tests and bench. Everything else builds.

Version: **0.16.0**, the official single-header release asset
`rapidyaml.v0.16.0.singlehdr.hpp`
(sha256 `0d0b8076174cf62f034406b03529fda542ebc9a17506d3bd6d949aedc4bfa6ab`).

To get it:

```sh
mkdir -p dep/rapidyaml
curl -L -o dep/rapidyaml/ryml_all.hpp \
  https://github.com/biojppm/rapidyaml/releases/download/v0.16.0/rapidyaml.v0.16.0.singlehdr.hpp
```

The build looks for `ryml_all.hpp` in this order and prints which one it used:

1. `dep/rapidyaml/ryml_all.hpp`
2. `$RYML_ROOT/ryml_all.hpp`

SCons compiles the header through `dep/rapidyaml.cpp` (it defines `RYML_SINGLE_HDR_DEFINE_NOW`)
into the static library `bin/<config>/lib/rapidyaml` with Barraquito's toolchain, variant and
flags. No CMake is needed. Code that uses YAML links this library.

The build defines `RYML_USE_ASSERT=0` for the library and for every source file. With assertions
on, 0.16.0 parses long single-line flow documents in quadratic time (issue #694). The fix (PR #695)
is not in a release yet. When a release with the fix ships, upgrade to it and remove the define.
