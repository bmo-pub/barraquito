# `bq::doc`, `bq::assoc_tree` and `bq::assoc_forest`

`#include <bq/doc.hpp>`

## Document

A **Document** is an **Associative Tree** (see [Associative Tree](#associative-tree)) with text
keys and an untagged byte **Flexarray** **Payload**. Every **Sub-document** (a Descendant of a
Document) is itself a Document. The bytes have no runtime type. A read gives them an
interpretation through the built-in codecs (see `payload_conversion.md`), which `<bq/doc.hpp>`
includes.

```cpp
template <class Allocator, std::size_t IndexThreshold>
using bq::basic_doc = bq::assoc_tree<Key, bq::flexarray<std::byte, void, PayloadAllocator>,
                                     KeyHash, KeyEqual, Allocator, IndexThreshold>;

template <std::size_t IndexThreshold>
using bq::pmr::basic_doc = bq::basic_doc<std::pmr::polymorphic_allocator<>, IndexThreshold>;

using bq::doc = bq::basic_doc<std::allocator<void>, 16>;
// = bq::assoc_tree<std::string, bq::flexarray<std::byte>, KeyHash, KeyEqual>
```

- `Key` is `std::basic_string<char>` with `Allocator` rebound to `char`.
- `KeyHash` and `KeyEqual` are transparent and take `std::string_view`: lookup by any text
  (`std::string_view`, a literal, a `std::string` with another allocator) does not build a `Key`,
  so it never allocates. `KeyHash` gives the same value as `std::hash<std::string_view>`. Name them
  as `bq::doc::children_type::hasher` and `key_equal`.
- `PayloadAllocator` is the type-agnostic allocator for the Payload (see `allocator.md`):
  `bq::aligned_allocator<std::byte>` for `std::allocator`,
  `bq::pmr::aligned_allocator<std::byte>` for `std::pmr::polymorphic_allocator`, otherwise
  `Allocator` rebound to `std::byte` (which must then be type-agnostic).
- `IndexThreshold` is forwarded to `bq::assoc_tree`.

```cpp
using namespace std::string_view_literals;

bq::doc root;
root.put(bq::single("server"sv) / bq::single("port"sv), 8080);   // creates missing Entries
root.put(bq::single("name"sv), "barraquito");
root.put(bq::append("item"sv), 1);
root.put(bq::append("item"sv), 2);                               // keys may repeat

root.as<int>(bq::locator("server/port"));                        // 8080
root.as<std::string>(bq::single("name"sv));                      // "barraquito"
root.as<int>(bq::nth("item", -1));                               // 2
root.as<int>(bq::single("name"sv), std::nullopt);                // empty: not a number

bq::doc& server = root.at(bq::single("server"sv));               // a Sub-document is a doc
```

### Allocators

`bq::pmr::basic_doc` (a `bq::basic_doc` with `std::pmr::polymorphic_allocator<>`) takes a memory
resource at the root. Keys, Payloads and nested Entries all allocate from it:

```cpp
using pmr_doc = bq::pmr::basic_doc<16>;

std::pmr::monotonic_buffer_resource arena;
pmr_doc root(&arena);
root.put(bq::single("title"sv), "Barraquito");
```

Copies, moves and lifetime follow `bq::tree`.

### Terminology

The serialized form that a Document is read from or written to is called *input* or *text*,
never "document" (ADR 0010).

## Associative Tree

An **Associative Tree** is a **Tree** (see `tree.md`) whose **Children** are an **Associative
Forest**: a sequence of child trees, each reachable by its position and by a key. Several children
may share a key. Each **Entry** pairs a key with one child tree; the key belongs to the entry, not
to the tree.

`bq::assoc_tree` is a `bq::tree` whose children are a `bq::ordered_multimap` (see
`ordered_multimap.md`), so the full interface of both applies.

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

### Template parameters

```cpp
bq::assoc_tree<Key, Payload, Hash = std::hash<Key>, KeyEqual = std::equal_to<Key>,
               Allocator = std::allocator<void>, std::size_t IndexThreshold = 16>
bq::assoc_forest<…same parameters…>    // = assoc_tree<…>::children_type

bq::pmr::assoc_tree<Key, Payload, Hash = std::hash<Key>, KeyEqual = std::equal_to<Key>,
                    std::size_t IndexThreshold = 16>
bq::pmr::assoc_forest<…same parameters…>
```

- `Key` has no default.
- `Allocator` may have any value type; it is rebound to the entry type.
- `IndexThreshold` is passed to the `ordered_multimap`.
- `bq::assoc_forest` names the children container, for use in signatures:
  `void load(bq::assoc_forest<std::string, int>& children);`.

For unique keys, use `bq::tree` with your own alias over `bq::ordered_map`.

### Allocators

`bq::pmr::assoc_tree` uses `std::pmr::polymorphic_allocator<>`. An arena given to the root reaches
every key, payload and nested entry:

```cpp
std::pmr::monotonic_buffer_resource arena;
bq::pmr::assoc_tree<std::pmr::string, std::pmr::string> doc(&arena);
doc.children().emplace_back("title", "Barraquito");   // key and payload allocate from arena
```

Copies, moves and lifetime follow `bq::tree`: a plain copy uses the default resource; use
`tree copy(doc, &arena);` to copy into an arena.
