# Tutorial 3: Load a mesh without a copy

In this tutorial, you load the terrain files from [Tutorial 2](02-mesh-document.md) and use their
arrays directly from the file mapping, without a copy. Then you check the data, print the metadata
as JSON, and make an editable copy.

You will learn:

- how to map a file into memory with `bq::mapped_file`;
- how to build a **Document View**, a read-only Document over the bytes of a bqd file;
- how to borrow arrays and structs from a view;
- how to write part of a Document as JSON;
- how to turn a view into an editable `bq::doc`.

The finished program is [`src/examples/mesh_read.cpp`](../../src/examples/mesh_read.cpp).

## Before you start

Complete [Tutorial 2](02-mesh-document.md). The directory `~/bq-tutorial` must hold `mesh.hpp`,
`terrain.bqd` and `terrain.bqz`.

## Step 1: Open the file as a Document View

Make a file `mesh_read.cpp`:

```cpp
#include "mesh.hpp"

#include <bq/doc_view.hpp>
#include <bq/format/bqd.hpp>
#include <bq/format/bqz.hpp>
#include <bq/format/json.hpp>
#include <bq/mapped_file.hpp>

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <span>
#include <string_view>

int main() {
    using namespace bq::literals;

    auto const plain = bq::bqd.view(bq::mapped_file("terrain.bqd"));
    if (!plain) {
        std::cerr << "terrain.bqd: read error at byte " << plain.error().offset << '\n';
        return 1;
    }
    std::cout << plain->as<std::string_view>(mesh::title) << '\n';
}
```

Compile and run:

```sh
g++ -std=c++23 -O2 -I$BQ_ROOT/src/root -I$BOOST_ROOT mesh_read.cpp \
    $BQ_ROOT/bin/gcc-release/lib/libbarraquito.a -o mesh_read
./mesh_read
```

The output is:

```text
terrain 256x256
```

What happened:

- `bq::mapped_file` maps the file into memory, read-only. The operating system loads the pages
  when the program reads them.
- `bq::bqd.view` checks the whole input and builds a `bq::doc_view`. The view holds the Keys and
  the structure, but its Keys and Payloads point into the mapping. No Payload is copied. The view
  owns the mapping, because you moved it in.
- `bq::bqd.view` returns a `std::expected`. It does not throw: a damaged file is an error value
  with the byte offset.
- `as<std::string_view>` borrows the text from the mapping.

## Step 2: Borrow the arrays and the bounding box

Add a function above `main`. It reads the arrays and the stored bounding box from any view:

```cpp
namespace {

void report(std::string_view const name, bq::doc_view const& view) {
    auto const positions = view.as<std::span<mesh::vec3 const>>(mesh::positions);
    auto const indices = view.as<std::span<std::uint32_t const>>(mesh::indices);
    auto const& stored = view.as<mesh::aabb const&>(mesh::bounds);

    std::cout << name << ": " << view.as<std::string_view>(mesh::title) << ", "
              << positions.size() << " vertices, " << indices.size() / 3 << " triangles, "
              << "height " << stored.min[2] << ".." << stored.max[2] << '\n';
}

} // namespace
```

In `main`, replace the line that prints the title with:

```cpp
    report("terrain.bqd", *plain);
```

Compile and run. The output is:

```text
terrain.bqd: terrain 256x256, 65536 vertices, 130050 triangles, height -0.99999..0.999959
```

`positions` and `indices` are spans into the file mapping. `stored` is a reference into the file
mapping. A view is read-only, so you must ask for `const` element types. `std::span<mesh::vec3>`
does not compile on a view.

The borrows work because the writer aligned each large Payload in the file, and a mapping starts
at a page boundary. If a Payload were not aligned for the type, `as` would throw
`bq::conversion_error` with the reason `insufficient_alignment`.

## Step 3: Check the data

Compute the bounding box from the positions, and compare it with the stored one. Add this function
to the anonymous namespace, above `report`:

```cpp
mesh::aabb measure(std::span<mesh::vec3 const> const positions) {
    mesh::aabb box{positions.front(), positions.front()};
    for (mesh::vec3 const& position : positions) {
        for (std::size_t axis = 0; axis < 3; ++axis) {
            box.min[axis] = std::min(box.min[axis], position[axis]);
            box.max[axis] = std::max(box.max[axis], position[axis]);
        }
    }
    return box;
}
```

In `report`, compute the measured box and print the result of the comparison. Replace the output
statement with:

```cpp
    auto const measured = measure(positions);

    std::cout << name << ": " << view.as<std::string_view>(mesh::title) << ", "
              << positions.size() << " vertices, " << indices.size() / 3 << " triangles, "
              << "height " << stored.min[2] << ".." << stored.max[2]
              << (measured.min == stored.min && measured.max == stored.max ? " (verified)"
                                                                           : " (MISMATCH)")
              << '\n';
```

Run the program again. The line now ends with `(verified)`. The loop read every vertex directly
from the file mapping.

## Step 4: Read the compressed file

A bqz file is compressed, so a view cannot point into the file. `bq::bqz.view` decompresses the
file into one buffer and builds the view over that buffer. Add to `main`:

```cpp
    auto const packed = bq::bqz.view(bq::mapped_file("terrain.bqz"));
    if (!packed) {
        std::cerr << "terrain.bqz: read error at byte " << packed.error().offset << '\n';
        return 1;
    }
    report("terrain.bqz", *packed);
```

The output now has a second line:

```text
terrain.bqz: terrain 256x256, 65536 vertices, 130050 triangles, height -0.99999..0.999959 (verified)
```

The same `report` function works on both views. The arrays in the buffer have the same alignment as
in the bqd file.

## Step 5: Print the metadata as JSON

Every Format can write a view. Add to `main`:

```cpp
    std::cout << "Properties as JSON: ";
    bq::json.write(plain->at("Properties"_loc), std::cout, bq::profile::native);
    std::cout << '\n';
```

`at` gives the Sub-document at the Locator. Only that part of the Document is written:

```text
Properties as JSON: {"Title":"terrain 256x256","Material":"grass","Metrical":{"Aabb":{"$b64":"AAAAAAAAAABc/3+/AAB/QwAAf0NI/X8/"}}}
```

The bounding box is binary, and JSON has no binary type. The Native Profile of JSON writes it as
`{"$b64": "…"}`, a **Form** that it reads back as the same bytes.

## Step 6: Make an editable copy

A view cannot change. To change the mesh, copy it into a `bq::doc`. Add to `main`, and add
`#include <string>` at the top:

```cpp
    bq::doc editable(*plain);
    editable.put(mesh::material, "snow");
    std::cout << "material in the copy: " << editable.as<std::string>(mesh::material)
              << ", in the file: " << plain->as<std::string_view>(mesh::material) << '\n';
```

The copy owns its Keys and Payloads. The output ends with:

```text
material in the copy: snow, in the file: grass
```

The copy costs as much as a normal read of the file. Use a view when you only read, and copy only
when you must change the data.

## What you learned

- `bq::bqd.view(bq::mapped_file(...))` loads a Document without a copy. The view is valid while it
  lives.
- Borrowed results (`std::span<T const>`, `T const&`, `std::string_view`) point into the file.
- `bq::bqz.view` gives the same view over compressed data, at the cost of one decompression.
- Any Format writes a view or a part of it.
- `bq::doc copy(view)` makes an editable Document.

## Next steps

- [Tutorial 4: Inspect and edit Documents with `bqt`](04-inspect-with-bqt.md) works with the same
  files from the command line.
- [Load large files fast](../how-to/formats/large-files.md) covers threads, limits and alignment.
- [Document View](../reference/api/doc_view.md) lists the rules of views.
