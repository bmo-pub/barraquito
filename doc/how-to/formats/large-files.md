# Load large files fast

Use this guide to load Documents of hundreds of megabytes (meshes, images, simulation results) with
the least time and memory.

## Use bqd or bqz for large data

Store large binary arrays in bqd or bqz. Text Formats write binary Payloads as base64, which is a
third larger and must be decoded.

| Format | Load | Size |
|---|---|---|
| bqd | fastest: a view copies no Payload | the raw size |
| bqz | one decompression, in parallel | smaller when the data compresses |

## Map the file and build a view

```cpp
#include <bq/doc_view.hpp>
#include <bq/format/bqd.hpp>
#include <bq/mapped_file.hpp>

auto const view = bq::bqd.view(bq::mapped_file("scene.bqd"));
if (!view) {
    // view.error().code, view.error().offset
}
auto const positions = view->as<std::span<vec3 const>>("Streams/Vertices/Positions"_loc);
```

- The operating system reads only the pages that the program touches.
- The view checks the whole structure once. After that, access does no bounds checks.
- The view owns the mapping. Keys, Payloads and borrowed results are valid while the view lives.

For a compressed file, use `bq::bqz.view` with the same arguments. It decompresses into one buffer
and releases the mapping.

## Read only a part

A view of a bqd file costs about the same for any Payload size. To read one Sub-document, build the
view, then convert only that part:

```cpp
bq::doc const metadata(view->at("Properties"_loc));
```

## Set limits for untrusted files

The readers check every length against the input. The defaults limit depth and Entry count. For
bqz, also limit the decompressed size, because a small file can claim gigabytes:

```cpp
auto const view = bq::bqz.view(bq::mapped_file(path), {.max_size = std::size_t(512) << 20});
```

The default `max_size` is 4 GiB.

## Keep arrays aligned

A borrow (`std::span<T const>`) needs the Payload to be aligned for `T`. The writer aligns large
Payloads to 64 bytes by default, and a mapping starts at a page boundary. A view over a
`std::vector<std::byte>` has only the alignment of `operator new`. When a borrow fails with
`insufficient_alignment`, read a copy (`as<bq::flexarray<T>>`) or load the bytes into aligned
memory.

## Check

- Do not map a file that another process can shorten while you use it. A read past the new end
  gives `SIGBUS` on POSIX or an exception on Windows, not an error code.
- `bq::mux.read` maps files of 1 MiB or more by itself, but it always builds a `bq::doc`, which
  copies every Payload.

## Related

- [Document View](../../reference/api/doc_view.md)
- [`bq::mapped_file`](../../reference/api/mapped_file.md)
- [Use threads for bqz](parallel-compression.md)
