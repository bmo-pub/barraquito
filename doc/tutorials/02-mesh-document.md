# Tutorial 2: Model a triangle mesh

In this tutorial, you build a terrain mesh as one Document. The mesh has two large arrays of
vertices, an array of triangle indices, and some metadata. Then you write it to a bqd file and to
a compressed bqz file.

You will learn:

- how to keep a binary array in a Payload, without a copy;
- how to keep a C++ struct in a Payload;
- how to read an array back as a `std::span`, without a copy;
- how to give the Paths of your data model names;
- how to write a Document to the binary Formats bqd and bqz.

The finished programs are [`src/examples/mesh.hpp`](../../src/examples/mesh.hpp) and
[`src/examples/mesh_write.cpp`](../../src/examples/mesh_write.cpp).

## Before you start

Complete [Tutorial 1](01-first-document.md). You need the built library and the `BQ_ROOT` and
`BOOST_ROOT` variables from it. Work in the same directory, `~/bq-tutorial`.

## The data model

A mesh has data of two kinds: large arrays (the **streams**) and small values (the
**properties**). The Document keeps both in one tree:

```text
Streams
  Vertices
    Positions      65536 × float[3]      binary
    Normals        65536 × float[3]      binary
Topology
  Faces
    Indices        390150 × uint32       binary
Properties
  Title            "terrain 256x256"     text
  Material         "grass"               text
  Metrical
    Aabb           struct aabb           binary
```

Every node in this tree is an Entry of the Document. The arrays are Payloads, the same as the
text values. A Payload is bytes, so it can hold text, a number or a megabyte of floats.

## Step 1: Name the Paths

Make a file `mesh.hpp`. It names the types and the Locators of the data model, so that the writer
and the reader use the same names:

```cpp
#pragma once

#include <bq/doc.hpp>

#include <array>
#include <cstdint>

namespace mesh {

using namespace bq::literals;

using vec3 = std::array<float, 3>;

struct aabb {
    vec3 min;
    vec3 max;
};

inline constexpr auto positions = "Streams/Vertices/Positions"_loc;
inline constexpr auto normals = "Streams/Vertices/Normals"_loc;
inline constexpr auto indices = "Topology/Faces/Indices"_loc;
inline constexpr auto title = "Properties/Title"_loc;
inline constexpr auto material = "Properties/Material"_loc;
inline constexpr auto bounds = "Properties/Metrical/Aabb"_loc;

} // namespace mesh
```

A `_loc` literal is checked when the program is compiled. A typo such as `"Streams/Vertices#x"`
does not compile.

## Step 2: Make the arrays

Make a file `mesh_write.cpp`. Start with a function that makes a square grid of `size × size`
vertices. The height of each vertex comes from a sine wave:

```cpp
#include "mesh.hpp"

#include <bq/format.hpp>

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <span>
#include <string>

namespace {

bq::doc make_grid(std::uint32_t const size) {
    bq::flexarray<mesh::vec3> positions(std::size_t(size) * size);
    bq::flexarray<mesh::vec3> normals(positions.size(), mesh::vec3{0.0f, 0.0f, 1.0f});
    mesh::aabb box{{0.0f, 0.0f, 0.0f}, {float(size - 1), float(size - 1), 0.0f}};

    for (std::uint32_t y = 0; y < size; ++y) {
        for (std::uint32_t x = 0; x < size; ++x) {
            float const height = std::sin(float(x) * 0.1f) * std::cos(float(y) * 0.1f);
            positions[y * size + x] = {float(x), float(y), height};
            box.min[2] = std::fmin(box.min[2], height);
            box.max[2] = std::fmax(box.max[2], height);
        }
    }

    bq::flexarray<std::uint32_t> indices(std::size_t(size - 1) * (size - 1) * 6);
    std::size_t next = 0;
    for (std::uint32_t y = 0; y + 1 < size; ++y) {
        for (std::uint32_t x = 0; x + 1 < size; ++x) {
            std::uint32_t const corner = y * size + x;
            for (std::uint32_t const index :
                 {corner, corner + 1, corner + size, corner + 1, corner + size + 1, corner + size}) {
                indices[next++] = index;
            }
        }
    }
```

`bq::flexarray<T>` is the array type of Barraquito. It is like a `std::vector` with a fixed
size. `positions(n)` makes `n` elements and does not initialize them. `normals(n, value)` sets all
elements to `value`.

## Step 3: Put the arrays into a Document

Add the end of the function:

```cpp
    bq::doc grid;
    grid.put(mesh::positions, std::move(positions));
    grid.put(mesh::normals, std::move(normals));
    grid.put(mesh::indices, std::move(indices));
    grid.put(mesh::title, "terrain " + std::to_string(size) + "x" + std::to_string(size));
    grid.put(mesh::material, "grass");
    grid.put(mesh::bounds, bq::bin(box));
    return grid;
}

} // namespace
```

What happened:

- `put(path, std::move(array))` moves the storage of the array into the Payload. No element is
  copied. After the call, `positions` is empty. Without `std::move`, `put` copies the bytes.
- `put` creates `Streams` and `Vertices` because they are missing.
- `bq::bin(box)` stores the bytes of the struct. Without `bq::bin`, the call does not compile:
  `put` finds no **Codec** for `aabb`. Use `bq::bin` for trivially copyable structs.
- The text values are stored as text, as in Tutorial 1.

## Step 4: Read the arrays back

Add `main`. It makes the grid and prints its size:

```cpp
int main(int argc, char** argv) {
    std::uint32_t const size = argc > 1 ? std::uint32_t(std::stoul(argv[1])) : 256;
    bq::doc const grid = make_grid(size);

    std::cout << grid.as<std::string>(mesh::title) << ": "
              << grid.as<std::span<mesh::vec3 const>>(mesh::positions).size() << " vertices, "
              << grid.as<std::span<std::uint32_t const>>(mesh::indices).size() / 3
              << " triangles\n";
}
```

`as<std::span<mesh::vec3 const>>` reads the Payload as an array of `vec3`. The span points into
the Payload: nothing is copied. Barraquito checks that the byte count is a multiple of
`sizeof(vec3)` and that the bytes are aligned for `vec3`. The type of the elements is your
promise: the Payload does not remember it.

Compile and run:

```sh
g++ -std=c++23 -O2 -I$BQ_ROOT/src/root -I$BOOST_ROOT mesh_write.cpp \
    $BQ_ROOT/bin/gcc-release/lib/libbarraquito.a -o mesh_write
./mesh_write
```

The output is:

```text
terrain 256x256: 65536 vertices, 130050 triangles
```

## Step 5: Write the mesh to files

Add these lines at the end of `main`:

```cpp
    bq::mux.write(grid, std::filesystem::path("terrain.bqd"));
    bq::mux.write(grid, std::filesystem::path("terrain.bqz"));
    std::cout << "terrain.bqd: " << std::filesystem::file_size("terrain.bqd") << " bytes\n"
              << "terrain.bqz: " << std::filesystem::file_size("terrain.bqz") << " bytes\n";
```

Compile and run again. The output ends with:

```text
terrain.bqd: 3133752 bytes
terrain.bqz: 1447260 bytes
```

- **bqd** is the binary Format of Barraquito. It stores the Keys, the Payloads and the structure,
  and nothing more. The arrays are about 3 MB, so the file is about 3 MB. bqd aligns each large
  Payload in the file, so that a reader can use the arrays in place.
- **bqz** is bqd compressed with LZ4. The terrain has a regular shape, so it compresses to less
  than half.

Try a smaller grid: `./mesh_write 16`. The files are much smaller, and the program is the same.

## What you learned

- A Payload can hold a large binary array. Arrays and text values live in the same tree.
- `put(path, std::move(array))` moves an array into a Document without a copy.
- `bq::bin(value)` stores a trivially copyable struct.
- `as<std::span<const T>>(path)` reads an array without a copy.
- Named Locators make the data model explicit, and the compiler checks their syntax.
- `bq::mux.write` writes bqd and bqz like any other Format.

## Next steps

- [Tutorial 3: Load a mesh without a copy](03-save-and-load-binary.md) reads the files back.
- [Store binary arrays in a Document](../how-to/document/store-binary-arrays.md) covers ownership,
  alignment and tags.
- [Binary data end to end](../explanation/binary-data-end-to-end.md) explains why one Document can
  replace a custom file format and its DTO classes.
