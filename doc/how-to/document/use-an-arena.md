# Build Documents in a memory arena

Use this guide when you build many short-lived Documents, for example one per network message, and
want to make allocation and destruction cheaper.

`bq::pmr::doc` is a Document that takes a `std::pmr` memory resource. All its Keys, Payloads and
Entries allocate from that resource. In a `std::pmr::monotonic_buffer_resource`, its destructor
does not visit the Entries.

## Build a Document in an arena

Give the resource to the root. Every Entry that you add uses it:

```cpp
#include <bq/doc.hpp>
#include <memory_resource>

using namespace bq::literals;

std::pmr::monotonic_buffer_resource arena(1 << 20);   // 1 MiB first block

bq::pmr::doc message(&arena);
message.put("header/id"_loc, 42);
message.put("body/text"_loc, "hello");

auto const built = bq::pmr::make_doc(&arena, {{"name", "viewer"}, {"port", 8080}});
```

Keep the resource alive longer than every Document that uses it.

## Read input into an arena

Every static Format object reads a `bq::pmr::doc`. Give the resource as the last argument:

```cpp
#include <bq/format/json.hpp>

auto const parsed = bq::json.read<bq::pmr::doc>(text, &arena);   // std::expected
```

With the Multiplexer, use `bq::pmr::mux`. It has the same calls as `bq::mux` and takes the
resource last:

```cpp
#include <bq/format.hpp>

bq::pmr::doc const loaded = bq::pmr::mux.read(text, bq::format::id::json, &arena);
bq::pmr::doc const file = bq::pmr::mux.read(std::filesystem::path("scene.bqz"), &arena);
```

## Copy between the heap and an arena

A plain copy of a `bq::pmr::doc` uses the default resource, as `std::pmr` containers do. Give the
resource to copy into an arena:

```cpp
bq::pmr::doc const copy(message, &arena);    // pmr::doc -> the arena
bq::doc const heap(message);                 // pmr::doc -> bq::doc on the heap
bq::pmr::doc const back(heap, &arena);       // bq::doc -> the arena
```

## Release the arena

Destroy the Documents, then the resource. With `std::pmr::monotonic_buffer_resource`, the
destructor of a `bq::pmr::doc` skips its Entries, so destruction costs almost nothing. You can
also call `arena.release()` after the Documents are destroyed, and use the arena again.

## Check

- Do not use `bq::pmr::doc` without an arena. On the default resource it is slower than
  `bq::doc`.
- Use `std::pmr::string` Keys, as `bq::pmr::doc` does. A pmr Tree with `std::string` Keys allocates
  its Keys on the heap and visits every Entry on destruction.
- If your own Payload type is in a pmr Tree and its destructor only returns memory, specialize
  `bq::pmr::releasable` for it. See
  [Destructor skip in a monotonic arena](../../reference/api/ordered_multimap.md#destructor-skip-in-a-monotonic-arena).

## Related

- [`bq::doc`](../../reference/api/doc.md#bqpmrdoc)
- [Memory and performance](../../explanation/memory-and-performance.md)
