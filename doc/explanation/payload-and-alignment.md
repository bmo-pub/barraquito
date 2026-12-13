# Payloads and alignment

This page explains how a Payload stores its bytes, how typed arrays move in and out of it without
copies, and why Barraquito aligns memory the way it does.

## A Payload is a Flexarray of bytes

The Payload of a Document is `bq::flexarray<std::byte>`: a contiguous array with a run-time size.
`bq::flexarray<T, Tag>` is the same class template for any trivially copyable `T`, with an
optional compile-time tag that names a role (for example `position`).

Two features matter for Documents:

- **Small arrays need no allocation.** The object is two words. Up to 15 bytes (on 64-bit
  platforms) live inside the object, as in a short string. Most values in configuration data are
  short numbers and words, so most Payloads never allocate.
- **Storage moves between types.** The allocator is *type-agnostic*: memory allocated for
  `float` can be released as `std::byte` with the same size and alignment. So
  `bq::flexarray<vec3>` can become a byte Payload and back with a pointer move, not a copy.

```cpp
doc.put(path, std::move(positions));                                  // moves the storage in
auto ref = doc.as<bq::flexarray_ref<vec3>>(path);
bq::flexarray<vec3> taken = ref.extract();                            // moves it out
```

## Borrow or copy

A read either borrows the bytes or copies them:

| Request | Result |
|---|---|
| `std::span<T const>`, `T const&`, `bq::flexarray_view<T const>` | a borrow: no copy, needs alignment |
| `bq::flexarray_ref<T>` | a borrow of the owner: resize, mutate, extract |
| `bq::bin<T>`, `bq::flexarray<T>`, `std::string`, numbers | a copy: always works |

A borrow is valid while the Payload is not changed and the Document lives. A view
(`bq::doc_view`) gives only `const` borrows.

## Why alignment depends on size

A borrow as `std::span<T const>` is a cast. C++ requires the address to be aligned for `T`. If the
Payload is not aligned, the read fails with `insufficient_alignment`.

The Payload allocator, `bq::aligned_allocator`, aligns a block of `n` bytes to
`min(64, bit_floor(n))`:

| Block size | Alignment |
|---|---|
| 1 byte | 1 |
| 17–31 bytes | 16 |
| 32–63 bytes | 32 |
| 64 bytes or more | 64 |

- **64 bytes for large blocks** is enough for SIMD types and cache lines. It does not depend on
  compiler flags.
- **Less for small blocks** keeps the fast path of `operator new`. A flat 64-byte alignment sent
  every short number Payload through the slow over-aligned allocation path of the C runtime, which
  cost about a third of the time of a JSON read with many numbers.
- **Nothing that fits loses alignment.** A type `U` that fits in `n` bytes has
  `alignof(U) <= bit_floor(n)`. So a cast of a whole block to `U` or `U[]` always has enough
  alignment.
- The rule depends only on the byte size, not on `T`, so a rebound allocator computes the same
  alignment and releases with the same `operator delete`.

Inline storage is an exception: its alignment is that of the object (8 on 64-bit platforms).
Casts check it.

## Alignment in files

A bqd writer pads each Payload to `min(max_alignment, bit_floor(size))` from the start of the
output, with `max_alignment` 64 by default. A view of the bytes keeps this alignment only when the
bytes start at an aligned address:

- A `bq::mapped_file` starts at a page boundary: borrows work.
- A `std::vector<std::byte>` has only the alignment of `operator new` (usually 16): borrows of
  types with a larger alignment can fail.

A misaligned Payload is not a read error. Only a borrow fails, and a copy still works. So a reader
never rejects valid data because of where it sits in memory.

## Related

- [Flexarray](../reference/api/flexarray.md), [Type-agnostic allocators](../reference/api/allocator.md)
- [Payload conversion](../reference/api/payload_conversion.md)
- [How to store binary arrays in a Document](../how-to/document/store-binary-arrays.md)
