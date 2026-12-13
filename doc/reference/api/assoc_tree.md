# `bq::assoc_tree` and `bq::assoc_forest`

`#include <bq/doc.hpp>` (or `<bq/tree.hpp>` and `<bq/ordered_multimap.hpp>`)

An **Associative Tree** is a **Tree** (see [`bq::tree`](tree.md)) whose **Children** are an **Associative
Forest**: a sequence of child trees, each reachable by its position and by a key. Several children
may share a key. Each **Entry** pairs a key with one child tree; the key belongs to the entry, not
to the tree.

`bq::assoc_tree` is a `bq::tree` whose children are a `bq::ordered_multimap` (see
[`bq::ordered_multimap`](ordered_multimap.md)), so the full interface of both applies.

```cpp
bq::assoc_tree<std::string, int> root(1);
auto& server = root.children().emplace_back("server", 2).second;
server.children().emplace_back("port", 8080);
root.children().emplace_back("item", 3);
root.children().emplace_back("item", 4);        // keys may repeat

root.children()[0].first;                       // "server": positional access
root.children().find("server")->second;         // lookup by key
root.children().count("item");                  // 2
```

## Template parameters

```cpp
bq::assoc_tree<Key, Payload, Hash = std::hash<Key>, KeyEqual = std::equal_to<Key>,
               Allocator = std::allocator<void>,
               template <class, class> class OrderContainer = bq::compact_vector,
               std::size_t IndexThreshold = 16>
bq::assoc_forest<…same parameters…>    // = assoc_tree<…>::children_type

bq::pmr::assoc_tree<Key, Payload, Hash = std::hash<Key>, KeyEqual = std::equal_to<Key>,
                    template <class, class> class OrderContainer = bq::compact_vector,
                    std::size_t IndexThreshold = 16>
bq::pmr::assoc_forest<…same parameters…>
```

- `Key` has no default.
- `Allocator` may have any value type; it is rebound to the entry type.
- The aliases pass `OrderContainer` and `IndexThreshold` to the `ordered_multimap` (see
  [Order container](ordered_multimap.md#order-container)).
- `bq::assoc_forest` names the children container, for use in signatures:
  `void load(bq::assoc_forest<std::string, int>& children);`.

For unique keys, use `bq::tree` with your own alias over `bq::ordered_map`.

## Allocators

`bq::pmr::assoc_tree` uses `std::pmr::polymorphic_allocator<>`. An arena given to the root reaches
every key, payload and nested entry:

```cpp
std::pmr::monotonic_buffer_resource arena;
bq::pmr::assoc_tree<std::pmr::string, std::pmr::string> doc(&arena);
doc.children().emplace_back("title", "Barraquito");   // key and payload allocate from arena
```

Copies, moves and lifetime follow `bq::tree`: a plain copy uses the default resource; use
`tree copy(doc, &arena);` to copy into an arena.
