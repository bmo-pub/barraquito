# Store binary arrays in a Document

Use this guide to put arrays of numbers or structs (vertices, pixels, samples) into a Document and
to read them back with or without a copy.

The element type must be trivially copyable, for example `float`, `std::uint32_t`,
`std::array<float, 3>`, or a struct of these.

## Put an array

Choose the call by the ownership that you want:

```cpp
#include <bq/doc.hpp>

using namespace bq::literals;
using vec3 = std::array<float, 3>;

bq::doc d;

std::vector<vec3> source(100, vec3{1, 2, 3});
d.put("copied"_loc, std::span<vec3 const>(source));   // copies the bytes

bq::flexarray<vec3> owned(100);
d.put("moved"_loc, std::move(owned));                 // takes the storage, no copy

d.put("scalar"_loc, bq::bin(std::uint64_t{7}));       // the bytes of one object
```

- A span, a `bq::flexarray_view` or a `bq::flexarray_ref` is copied.
- An rvalue `bq::flexarray` with the default allocator gives its storage to the Payload. After the
  call it is empty. An lvalue `bq::flexarray` is copied.
- `bq::bin(value)` stores the bytes of one object. Without `bq::bin`, a number is stored as text
  (`put(7)` stores `"7"`).

To fill an array in place before you put it, make a `bq::flexarray<T>(n)`: it has `n` elements
that are not initialized.

## Read an array without a copy

```cpp
std::span<vec3 const> const view = std::as_const(d).as<std::span<vec3 const>>("copied"_loc);
std::span<vec3> const edit = d.as<std::span<vec3>>("moved"_loc);    // mutable: a non-const doc
std::uint64_t const value = d.as<bq::bin<std::uint64_t>>("scalar"_loc);
```

- The span points into the Payload. It is valid until the Payload changes.
- On a `const` Document or a Document View, ask for `const` elements.
- `as` checks that the byte count is a multiple of `sizeof(T)` and that the address is aligned for
  `T`. On failure it throws `bq::conversion_error` (`incompatible_size` or
  `insufficient_alignment`). Use `as<…>(path, std::nullopt)` to get an empty `std::optional`
  instead.
- `std::span<T, N>` also checks that there are exactly `N` elements.

## Read an array as an owned copy

```cpp
bq::flexarray<vec3> const copy = d.as<bq::flexarray<vec3>>("copied"_loc);
```

A copy does not need aligned bytes.

## Take an array out of the Document

```cpp
bq::flexarray<vec3> taken = d.as<bq::flexarray_ref<vec3>>("moved"_loc).extract();
// d.at("moved"_loc).payload() is now empty
```

`extract` moves the storage out. No bytes are copied.

## Give an array a role

A tag type gives a compile-time role to an array, so that you cannot mix positions and normals:

```cpp
struct position;
auto const positions = d.as<bq::flexarray_view<vec3 const, position>>("copied"_loc);
```

The tag is not stored in the Payload. Choose it when you read.

## Keep arrays aligned in files

The bqd and bqz writers align each Payload to `min(max_alignment, bit_floor(size))`. The default
`max_alignment` is 64, enough for SIMD types. A view over a `bq::mapped_file` keeps this
alignment, because a mapping starts at a page boundary. A `std::vector<std::byte>` or
`std::string` buffer has only the alignment of `operator new`.

If a reader must borrow a type with a larger alignment, write with a larger `max_alignment`:

```cpp
bq::bqd.write(d, std::ranges::subrange(std::back_inserter(bytes), std::unreachable_sentinel),
              {.max_alignment = 256});
```

## Check

- Bytes are stored in the native byte order. A file written on a little-endian machine has
  little-endian numbers.
- The Payload does not record the element type. The reader must know it, for example from the
  data model or from a Key next to the array.

## Related

- [Payload conversion](../../reference/api/payload_conversion.md#binary-values-and-arrays)
- [Flexarray](../../reference/api/flexarray.md)
- [Payloads, alignment and allocators](../../explanation/payload-and-alignment.md)
