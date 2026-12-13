# Binary data from end to end

Barraquito was made to move large binary arrays (vertex buffers, images, simulation fields)
together with their structure and metadata, with as few copies as possible. This page follows one
array through a program and shows where bytes are copied and where they are not.

## The usual problem

A mesh is a set of arrays and a small amount of metadata. Many programs keep the metadata in JSON
and the arrays in a separate binary file, or define a DTO for each type and a serializer for each
DTO. Each layer copies the data, and each new type needs new code.

In Barraquito the mesh is one Document. Arrays are Payloads, metadata are other Entries, and the
same Document type also holds the configuration and messages of the program.

```text
terrain
├── Streams/Vertices/Positions   786432 bytes (65536 × vec3)
├── Streams/Vertices/Normals     786432 bytes
├── Topology/Faces/Indices       1560600 bytes
└── Properties/Title, Material, Metrical/Aabb
```

## The path of one array

| Step | Code | Copy? |
|---|---|---|
| fill an array | `bq::flexarray<vec3> positions(n)` | – |
| put it in the Document | `doc.put(path, std::move(positions))` | no: the storage moves |
| write bqd | `bq::bqd.write(doc, out)` | one copy into the output |
| map the file | `bq::mapped_file("terrain.bqd")` | no: the OS maps pages |
| build a view | `bq::bqd.view(std::move(file))` | no: Keys and Payloads point into the map |
| read the array | `view->as<std::span<vec3 const>>(path)` | no: a borrow |
| upload to the GPU | `glBufferData(..., span.data(), ...)` | the upload itself |

Only the write and the upload touch every byte. The load costs work in proportion to the number of
Entries, not the size of the Payloads.

## What makes it work

**Untyped Payloads.** A Payload is bytes, so it can hold a raw array. A Format that has no
binary type writes the bytes as base64, and the data still round-trips. See
[The Document model](document-model.md).

**Storage transfer.** `bq::flexarray<T>` and the Payload type share one allocator design. Moving a
`bq::flexarray<vec3>` into a Payload, or taking it back with `flexarray_ref::extract()`, moves the
pointer. See [Payloads and alignment](payload-and-alignment.md).

**Alignment.** A borrow as `std::span<T const>` needs the bytes aligned for `T`. The Payload
allocator aligns large blocks to 64 bytes, and the bqd writer pads Payloads to the same alignment
in the file. A file mapping starts at a page boundary, so the alignment is still there after a
load.

**A read-only view.** `bq::doc_view` is a Document whose Keys and Payloads point into the input. It
checks the whole input once when it is built. After that, access does no bounds checks, and
destroying it is constant time. See [Tree architecture](tree-architecture.md).

**Compression in parallel.** bqz is bqd in an LZ4 frame. It is often half the size. A view of bqz
decompresses into one buffer, with several threads when you allow it, and then works as a bqd view.

## Where copies still happen

- `bq::doc` from a Format always owns its Payloads, so `bq::bqd.read` and `bq::mux.read` copy them.
  Use `bqd.view` when you only read.
- A text Format writes base64 and must decode it on read.
- A borrow on a misaligned Payload fails with `insufficient_alignment`. Reading a copy
  (`as<bq::flexarray<T>>`) always works.
- A view is read-only. To edit, convert it: `bq::doc copy(*view)` copies every Payload.

## The same model for small data

The model has no special case for large data. A configuration file, a network message and a mesh
are all Documents, so one set of tools (Paths, Merge, Codecs, Formats, `bqt`) serves all of them. A
program can merge a user override into its configuration with the same call that patches the
metadata of a scene.

## Related

- [Tutorial 3: Load a mesh without a copy](../tutorials/03-save-and-load-binary.md)
- [How to load large files fast](../how-to/formats/large-files.md)
- [The bqd and bqz Formats](bqd-and-bqz.md)
