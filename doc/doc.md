# `bq::doc`, `bq::assoc_tree` and `bq::assoc_forest`

`#include <bq/doc.hpp>`

## Document

A **Document** is an **Associative Tree** (see [Associative Tree](#associative-tree)) with text
keys and an untagged byte **Flexarray** **Payload**. Every **Sub-document** (a Descendant of a
Document) is itself a Document. The bytes have no runtime type. A read gives them an
interpretation through built-in payload codecs (see [Payload conversion](payload_conversion.md)).
`<bq/doc.hpp>` also includes the [pair/tuple structural codec](structural_conversion.md#built-in-positional-pairs-and-tuples).

```cpp
using bq::doc = bq::assoc_tree<std::string, bq::flexarray<std::byte>, KeyHash, KeyEqual>;
```

- `KeyHash` and `KeyEqual` are transparent and take `std::string_view`: lookup by any text
  (`std::string_view`, a literal, a `std::string` with another allocator) does not build a
  `std::string`, so it never allocates. `KeyHash` gives the same value as
  `std::hash<std::string_view>`. Name them as `bq::doc::children_type::hasher` and `key_equal`.
- The Payload uses `bq::aligned_allocator<std::byte>`, the type-agnostic default of
  `bq::flexarray` (see `allocator.md`).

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

`bq::doc` uses `std::allocator`. For a Document in a memory resource, spell the
`bq::pmr::assoc_tree` with the same parts. Keys, Payloads and nested Entries all allocate from the
resource given to the root:

```cpp
using pmr_doc = bq::pmr::assoc_tree<std::pmr::string, bq::pmr::flexarray<std::byte>,
                                    bq::doc::children_type::hasher,
                                    bq::doc::children_type::key_equal>;

std::pmr::monotonic_buffer_resource arena;
pmr_doc root(&arena);
root.put(bq::single("title"sv), "Barraquito");
```

Copies, moves and lifetime follow `bq::tree`.

### Interop Documents

`read(input, bq::format::interop)` (JSON and YAML) gives a Document that keeps types, tags and
YAML references in reserved `$bq:` spellings. Query them without parsing those spellings:

```cpp
#include <bq/format/interop.hpp>        // bq::interop::kind, tag, is_null, escaped, unescaped
#include <bq/format/yaml/interop.hpp>   // bq::yaml::anchor, alias

auto doc = bq::yaml::read(text, bq::format::interop).value();
bq::interop::kind(node);          // node_kind::scalar, sequence or mapping (Classification)
bq::interop::tag(node);           // "int", "!Ref", "set", …; empty when none
bq::interop::is_null(node);       // the scalar's type is null
bq::yaml::anchor(node);           // the anchor name; empty when none
bq::yaml::alias(node);            // the anchor name of a value alias; empty when not an alias
bq::yaml::alias(key);             // the same for a Key alias
```

The results view the Document's own text. They classify a Tree that is not valid Interop as the
writers do, and give empty text where a writer gives `invalid_value`.

**Escape untrusted text.** A raw `put` on an Interop Document takes Document spelling, for
Payloads and for Keys: `put("$bq:[]")` turns a string into a sequence, and `put("$bq:*db_password")`
makes an alias that copies the password when that anchor exists. Pass third-party text through
`bq::interop::escaped` first (it adds one `$` to a text of the form `$`ⁿ`bq:…`, as the readers
do); `bq::interop::unescaped` removes it, as the writers do:

```cpp
doc.put(bq::single(bq::interop::escaped(untrusted_key)), bq::interop::escaped(untrusted_value));
```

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
