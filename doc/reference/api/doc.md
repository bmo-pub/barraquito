# `bq::doc` and `bq::pmr::doc`

`#include <bq/doc.hpp>`

A **Document** is an **Associative Tree** (see [`bq::assoc_tree`](assoc_tree.md)) with text
keys and an untagged byte **Flexarray** **Payload**. Every **Sub-document** (a Descendant of a
Document) is itself a Document. The bytes have no runtime type. A read gives them an
interpretation through built-in payload codecs (see [Payload conversion](payload_conversion.md)).
`<bq/doc.hpp>` also includes the [pair/tuple structural codec](codecs.md#built-in-positional-pairs-and-tuples).

```cpp
using bq::doc = bq::assoc_tree<std::string, bq::flexarray<std::byte>, KeyHash, KeyEqual>;
```

- `KeyHash` and `KeyEqual` are transparent and take `std::string_view`: lookup by any text
  (`std::string_view`, a literal, a `std::string` with another allocator) does not build a
  `std::string`, so it never allocates. `KeyHash` gives the same value as
  `std::hash<std::string_view>`. Name them as `bq::doc::children_type::hasher` and `key_equal`.
- The Payload uses `bq::aligned_allocator<std::byte>`, the type-agnostic default of
  `bq::flexarray` (see [Type-agnostic allocators](allocator.md)).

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

## `bq::pmr::doc`

`bq::doc` uses `std::allocator`. `bq::pmr::doc` is the same Document with
`std::pmr::polymorphic_allocator<>` and `std::pmr::string` Keys. Keys, Payloads, nested Entries,
order arrays and the index all allocate from the resource given to the root:

```cpp
std::pmr::monotonic_buffer_resource arena;
bq::pmr::doc root(&arena);
root.put(bq::single("title"sv), "Barraquito");

auto built = bq::pmr::make_doc(&arena, {{"name", "barraquito"}, {"port", 8080}});
auto read = bq::json.read<bq::pmr::doc>(text, &arena).value();   // allocator is always last
```

`bq::pmr::doc` is meant for an arena from the caller. Without one (on the default resource) it is
slower than `bq::doc`.

In a `std::pmr::monotonic_buffer_resource`, destroying a `bq::pmr::doc` does not walk its Entries
(see [the destructor skip](ordered_multimap.md#destructor-skip-in-a-monotonic-arena)).

A `pmr` Tree with `std::string` Keys compiles, but its Keys allocate from the heap, not from the
resource, and they turn off the destructor skip.

There is no `bq::pmr::json` (or other `pmr` Format object): every static Format already reads any
Document Tree with `read<bq::pmr::doc>(input[, profile][, options], allocator)`, and `write` takes
any Document Tree.

Copies, moves and lifetime follow `bq::tree`: a plain copy uses the default resource; use
`bq::pmr::doc copy(root, &arena);` to copy into an arena.

`bq::pmr::mux` is the Multiplexer for `bq::pmr::doc`; see
[Multiplexer](../formats/mux.md).

## Interop Documents

`read(input, bq::profile::interop)` (for example JSON or YAML) gives a Document that keeps types, tags and
YAML references in reserved `$bq:` spellings. Query them without parsing those spellings:

```cpp
#include <bq/format/annotation.hpp>     // bq::annotation::kind, qualifier, escaped, unescaped
#include <bq/format/yaml/interop.hpp>  // bq::format::yaml::anchor, alias

auto doc = bq::yaml.read(text, bq::profile::interop).value();
bq::annotation::kind(node);          // node_kind::scalar, sequence or mapping (Classification)
bq::annotation::qualifier(node);     // "int", "!Ref", "set", …; empty when none
bq::format::yaml::anchor(node);      // the anchor name; empty when none
bq::format::yaml::alias(node);       // the anchor name of a value alias; empty when not an alias
bq::format::yaml::alias(key);        // the same for a Key alias
```

The results view the Document's own text. They classify a Tree that is not valid Interop as the
writers do, and give empty text where a writer gives `invalid_value`.

**Escape untrusted text.** A raw `put` on an Interop Document takes Document spelling, for
Payloads and for Keys: `put("$bq:[]")` turns a string into a sequence, and `put("$bq:*db_password")`
makes an alias that copies the password when that anchor exists. Pass third-party text through
`bq::annotation::escaped` first (it adds one `$` to a text of the form `$`ⁿ`bq:…`, as the readers
do); `bq::annotation::unescaped` removes it, as the writers do:

```cpp
doc.put(bq::single(bq::annotation::escaped(untrusted_key)), bq::annotation::escaped(untrusted_value));
```

