# Convert between `bq::doc`, `bq::pmr::doc` and `bq::doc_view`

Use this guide to change the type of a Document, for example to edit a read-only view, or to move
a Document into a memory arena.

## Copy a view into an editable Document

```cpp
#include <bq/doc_view.hpp>
#include <bq/format/bqd.hpp>

using namespace bq::literals;

auto const view = bq::bqd.view(bq::mapped_file("scene.bqd"));

bq::doc const whole(*view);                         // the whole Document
bq::doc const part(view->at("server"_loc));         // one Sub-document
```

## Copy into or out of an arena

```cpp
std::pmr::monotonic_buffer_resource arena;

bq::pmr::doc const in_arena(*view, &arena);         // view -> arena
bq::pmr::doc const from_heap(document, &arena);     // bq::doc -> arena
bq::doc const on_heap(in_arena);                    // arena -> bq::doc
```

## What the copy keeps

The copy is exact: every Key and Payload byte, the order of the Entries, and repeated Keys. Each
level of the copy allocates once.

## What does not convert

- **A Document into a view.** A view is built only from bqd bytes. Write the Document to bqd, then
  build a view over the bytes.
- **Into Children without `emplace_back`.** For example, a `bq::tree` with `std::map` Children is
  not a target. Copy the Entries yourself, for example with a
  [Traversal](../document/walk-a-document.md).

## Choose when to convert

A view and one copy cost about as much as one read into a `bq::doc`: the copy does the allocations
that the view skipped. When you only read, keep the view. Convert when you must change the data or
keep it after the input bytes are gone.

## Related

- [`bq::tree`: Converting between tree types](../../reference/api/tree.md#converting-between-tree-types)
- [Document View](../../reference/api/doc_view.md)
