# The bqd and bqz Formats

This page explains why Barraquito has its own binary Format, bqd, and its compressed form, bqz, and
why their bytes look as they do.

## Goals

bqd stores any Document with these goals, in this order:

1. Load fast, especially into a read-only view with no copies.
2. Keep large Payloads aligned, so a view can lend them as typed arrays.
3. Stay readable in a hex dump, and let a person write small files in a text editor.

Text Formats cannot reach goal 1 or 2: they must parse every byte and decode base64. Existing
binary Formats (CBOR, MessagePack, BSON) have value types that the Document does not need, and do
not align Payloads.

## Lead bytes

Each part of the input (Key, Payload, container, size) starts with a **lead byte**. The lead byte
names the part and the width of the length after it: 1, 4 or 8 bytes, little-endian.

- A reader decides the width from one byte, with no data-dependent loop. LEB128 would make files
  30–40% smaller, but view builds slower, and it is harder to implement on other platforms.
- Fixed 4-byte lengths would build views a little faster, but cost 4 bytes for every short Key and
  make nothing readable.

Short Keys and Payloads of ordinary characters can be written as **runs**, with no lead byte, up
to the next reserved byte. This is why a dump shows Keys and short values as text:

```text
^name~viewer server^host~localhost port~8080 plugins^~mesh~image
```

The reserved bytes are fixed (`0x00`–`0x1F`, `0x7F`, `` ~ ` ^ { } ``). A new reserved byte would
change how existing runs read, so the set cannot grow.

## No header

A bqd file starts directly with the root. There is no magic number and no version. Formats are
detected by file extension (see [How Formats are designed](formats.md)), so a magic number would
not help.

Incompatible changes to the Format are unlikely. If one happens, these guarantees apply:

- New versions of Barraquito read bqd files that old versions wrote.
- Old versions do not misread files in the new form. They stop with a read error.

A version tag at the start of the file can be added in that case.

## Padding

The writer inserts filler bytes before each large Payload, so that it starts at
`min(max_alignment, bit_floor(size))` from the start of the output. The default `max_alignment` is
64. The reader skips fillers and never computes padding, so files written with any alignment
read the same way. See [Payloads and alignment](payload-and-alignment.md).

## Counted and end-marked containers

A container is **counted** by default: its Entry count comes first, so a reader can reserve
memory once. A container can also be **end-marked** (`{` … `}`), for hand-written files and for
writers that do not know the count. End-marked containers load more slowly.

## bqz: bqd in a standard LZ4 frame

bqz is the output of the bqd writer inside a standard LZ4 frame. The `lz4` command-line tool can
decompress a bqz file to a valid bqd file, and compress a bqd file to a valid bqz file.

- **LZ4, not zstd.** zstd gives files 15–27% smaller, but decodes 1.6–3.1× slower. Load speed comes
  first.
- **Plain bytes, no filters.** Filters that reorder array bytes (byte shuffle, delta) compress
  better, but every reader would need them. The simple frame is fast enough, and filters can come
  later.
- **A Format of its own.** bqz is separate from bqd, so the extension selects it, and plain bqd
  needs no lz4. bqz has the same options as bqd plus the compression options.
- **Independent blocks.** The writer splits the data into blocks of 1 MiB with no links between
  them, so several threads can decompress them at the same time.
- **A size limit.** A frame can claim any size, and one zero-filled Payload is one Entry, so
  `max_entries` does not protect against a decompression bomb. `max_size` (default 4 GiB) does.

## Threads without a library pool

Parallel calls take their threads from an **Executor** that the program installs, or start and
join their own threads for the call. The library keeps no pool of its own: a pool in a library has
problems with static destruction, DLL unload and `fork`, and competes with the program's own
pool. The calling thread always works too, so a call on a busy or nested pool cannot deadlock.

## Related

- [bqd reference](../reference/formats/bqd.md), [bqz reference](../reference/formats/bqz.md)
- [Binary data from end to end](binary-data-end-to-end.md)
- [Benchmarks](benchmarks.md): bqd and bqz against JSON, MessagePack and XML on real asset data
- [How to use threads for bqz](../how-to/formats/parallel-compression.md)
