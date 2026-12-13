# Tree architecture

This page explains how the C++ types under the Document fit together, and why they are designed
this way.

## Layers

```text
bq::tree<Payload, Children>          an adaptor: one Payload, one container of child Trees
 └─ bq::assoc_tree<Key, Payload, …>  bq::tree over bq::ordered_multimap: keyed Children
     └─ bq::doc                      Key = std::string, Payload = bq::flexarray<std::byte>
 └─ bq::doc_view                     bq::tree over read-only view_children
```

## `bq::tree` is an adaptor

`bq::tree` adapts a container that you choose, as `std::stack` adapts a container. `Children` is a
template that takes the child type: `std::vector`, a `std::map` alias, or `bq::ordered_multimap`.
The tree shows the container as it is and adds no child API of its own. It adds only navigation
(Paths, `at`, `find`, `[]`, `erase`, `put`, `as`, `merge`).

Reasons:

- Each program has different needs for its Children: order, lookup speed, repeated Keys. An
  adaptor lets the program choose, and gives the full API of the chosen container.
- Every child is a `bq::tree` too, so the navigation members work at every depth.
- There are no parent links. A Sub-document can move or be copied without fix-ups.

The tree is allocator-aware in the standard way (uses-allocator construction). A `std::pmr`
allocator given to the root reaches every Payload and every container below it.

Some limits come from this design:

- `Children<tree>` is instantiated while `tree` is incomplete. The standard promises this only for
  `vector`, `list` and `forward_list`. `map`, `set` and the unordered containers work on the
  supported standard libraries and are tested.
- Destruction, copy and comparison recurse once per level, so a very deep tree can overflow the
  stack. This is one reason every reader has a depth limit.

## Keyed Children: `bq::ordered_multimap`

A Document needs Children that keep input order, allow repeated Keys, give random access, find a
Key fast, and keep references stable. Boost.MultiIndex can do this, but an empty MultiIndex
container allocates about 690 bytes. Most containers in a Document are small or empty (every leaf
has one), so Barraquito has its own container:

- one allocation per element, so references are stable;
- a hash index that is built only when the size passes 16, and a linear scan below that;
- an empty container allocates nothing;
- the order is kept in `bq::compact_vector`, a vector whose object is two pointers.

## Read-only views

`bq::doc_view` is also a `bq::tree`, with `std::string_view` Keys and byte-view Payloads that
point into the input. Its Children container stores one array of Entries per level. Because it is
a `bq::tree`, the same Paths, Locators and decoding Codecs work on it. A view is move-only and owns
its input (a mapping or a byte container) or borrows it.

## Conversion between tree types

`bq::doc`, `bq::pmr::doc` and `bq::doc_view` convert through one rule: `bq::tree` has explicit
converting constructors from any other tree whose Keys and Payloads convert. The copy keeps
Entry order, repeated Keys and Payload bytes. A view is never a target: to get a view of a
`bq::doc`, write bqd and view the bytes.

Format writers take any tree with text Keys and byte Payloads. So a view transcodes to JSON with
no `bq::doc` in between.

## Navigation as members over compile-time Paths

A Path is a compile-time list of Segments built with `/`. Resolution is a member function, so it
works on every tree type and every depth, and its cost is only the lookups. See
[Paths and Locators](paths-and-locators.md).

## Related

- [`bq::tree`](../reference/api/tree.md), [`bq::assoc_tree`](../reference/api/assoc_tree.md)
- [Ordered Multimap](../reference/api/ordered_multimap.md), [Compact Vector](../reference/api/compact_vector.md)
- [Memory and performance](memory-and-performance.md)
