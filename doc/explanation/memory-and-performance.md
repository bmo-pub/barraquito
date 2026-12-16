# Memory and performance

This page explains where a Document spends memory and time, and which design choices keep the
costs low. Use it to choose between `bq::doc`, `bq::pmr::doc` and `bq::doc_view`.

## Most containers are small

In a typical Document, most Entries are leaves: a Key and a short value. Every leaf still has a
Children container. So the cost of an *empty* container and of a *short* value decides the memory
use of the whole Document.

- **Empty Children allocate nothing.** `bq::ordered_multimap` allocates only when the first
  Entry is added. Its order array is a `bq::compact_vector`: an object of two pointers, with the
  capacity stored in the heap block. An empty vector holds no allocation.
- **Short Payloads allocate nothing.** A Flexarray holds up to 15 bytes inside its object. Most
  numbers, flags and names fit.
- **Lookup scales with size.** Small Children use a linear scan, which is the fastest way for a
  few Entries. The hash index is built when the size passes 16.

`bq::compact_vector` is a full `std::vector` replacement. It is the right choice for containers
that usually stay empty or small and that occur in large numbers, such as the Children of every
leaf. It saves at least one word per object, and an empty vector costs nothing on the heap.
Reading `capacity()` reads the heap block, and every block has a small header. When the vectors
are few or large, use `std::vector`.

## Three ways to hold a Document

| Type | Build | Access | Destroy | Use it when |
|---|---|---|---|---|
| `bq::doc` | one allocation per Entry (most) | normal | walks every Entry | general use; the Document lives long or changes |
| `bq::pmr::doc` in a monotonic arena | bump allocation | normal | free, no walk | many short-lived Documents: requests, messages, batch jobs |
| `bq::doc_view` | one array per level, no Payload copy | read-only | free | large files that you only read |

### Arenas

`bq::pmr::doc` takes a `std::pmr::memory_resource`. With a
`std::pmr::monotonic_buffer_resource`, allocation is a pointer bump, and release does nothing.
Barraquito uses this: when every part of a Document only returns memory to the arena, the
destructor skips the walk over the Entries. This makes arena loads with many Entries 11–27%
faster.

The check is exact. The resource must be exactly `std::pmr::monotonic_buffer_resource`; a derived
resource can do work in `deallocate`, so it keeps the walk. Your own Payload types can opt in with
`bq::pmr::releasable`, but a wrong opt-in leaks resources.

Without an arena, `bq::pmr::doc` is slower than `bq::doc`, because each allocation goes through a
virtual call. Use it only with an arena.

### Views

A `bq::doc_view` over bqd input points into the input for every Key and Payload. Building it costs
work in proportion to the number of Entries. All checks run once, at build time, so access needs
no checks. Its nodes are trivially destructible, so destroying a view is constant time.

## Reading text Formats

- **Inputs.** A reader parses a contiguous buffer. A stream is first read into one reused
  thread-local buffer (freed when it grows past 1 MiB), because parsing through stream iterators is
  several times slower.
- **Outputs.** A writer writes into a buffered Sink. A `std::back_inserter` and a stream are
  buffered for you.
- **Multiplexer.** `bq::mux` decodes the Settings on each call. This costs tens of nanoseconds,
  much less than the smallest parse.

## Parallel work

Only bqz uses more than one thread. Threads are off by default. When you turn them on, the
library takes helpers from your Executor, or starts threads for the one call. It keeps no thread
pool of its own. See [The bqd and bqz Formats](bqd-and-bqz.md#threads-without-a-library-pool).

## Limits protect the stack

The tree destructor, copy and comparison recurse once per level, and so do the readers. Every
reader has a default depth limit (32 or 64) for this reason. A tree that you build in code has no
limit: a tree deeper than the stack allows still crashes.

## Related

- [Benchmarks](benchmarks.md): measured speed against third-party libraries
- [Tree architecture](tree-architecture.md)
- [How to build Documents in a memory arena](../how-to/document/use-an-arena.md)
- [Ordered Multimap](../reference/api/ordered_multimap.md), [Compact Vector](../reference/api/compact_vector.md)
