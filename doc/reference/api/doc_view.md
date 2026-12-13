# Document View: `bq::doc_view`

`#include <bq/doc_view.hpp>` (and `<bq/format/bqd.hpp>` for `bq::bqd.view`)

A **Document View** is a read-only Document whose Keys and Payloads point into the input bytes.
[bqd](../formats/bqd.md) builds one, and [bqz](../formats/bqz.md) builds one over its decompressed bytes. A view copies
no Keys and no Payloads, so it loads a Payload of any size in about 100 ns and costs 7–15 ns per
Entry, where a load into `bq::doc` costs 58–127 ns per Entry. Use it to read a large input once,
or to read part of it.

```cpp
bq::mapped_file file("data.bqd");                              // page-aligned
auto const view = bq::bqd.view(std::move(file));               // the view owns the mapping
int const port = view->as<int>(bq::locator("server/port"));    // Resolution and Codecs work
auto const samples = view->as<std::span<float const>>(bq::single("samples"sv));
```

## Types

- `bq::doc_view_node` is `bq::tree<bq::flexarray_view<std::byte const>, bq::view_children>`.
  Keys are `std::string_view`; Payloads are `flexarray_view<std::byte const>`; an omitted Payload is
  an empty view. Nodes are trivially destructible.
- `bq::doc_view` derives from `doc_view_node` and holds the arena of the nodes and, for owned
  inputs, the input bytes. `bytes()` returns the input. It moves but does not copy. A moved-from
  view, and the view of an empty input, is the empty Document View.
- `bq::view_children` is the read-only Children type: one array per level, with the lookups of
  `bq::ordered_multimap` (`find`, `find_nth`, `equal_range`, `count`, `contains`). A level of more
  than 16 Entries has a hash index.

## Building

`bq::bqd.view(input, options = {}, upstream = std::pmr::get_default_resource())` returns
`std::expected<bq::doc_view, bq::format::bqd::read_error>`. It runs every check of a bqd read, with
the limits in `options`; after it returns, access does no bounds checks. On an error it leaves
nothing allocated. The arena and the view's state come from `upstream`.

| Input | Bytes |
|---|---|
| `std::span<std::byte const>`, or an lvalue contiguous range of `std::byte`, `char` or `unsigned char` | borrowed |
| rvalue `bq::mapped_file`, `std::vector<std::byte>`, `std::string`, `bq::flexarray<std::byte>` | owned: moved into the view |

## Lifetime contract

- **Borrowed bytes**: the caller keeps them alive and unchanged while the view lives, as for
  `std::string_view`.
- Every Key, Payload, node and borrowed Codec result (`std::string_view`, `std::span<T const>`,
  `T const&`) is valid until the `doc_view` is destroyed or assigned to. A move of the view keeps
  them valid: only a pointer and the root move.
- A node reference (`view.at(p)`) does not keep the view alive.

## Alignment rule

Payload alignment depends on the writer's `max_alignment` and on the address of the input. A
misaligned Payload is not a read error. Typed access follows the Codec rule:

- **Borrowing targets** (`std::span<T const>`, `flexarray_view<T const>`, `T const&`,
  `bin<T const&>`, `std::basic_string_view<C>`) give `conversion_reason::insufficient_alignment`
  when the Payload is not aligned for `T`, and `incompatible_size` as for every Payload.
- **Copying targets** (`bin<T>`, `flexarray<T>`, `std::basic_string<C>`, the numeric text scalars)
  copy the bytes and never check alignment.
- To borrow, write with `max_alignment >= alignof(T)` (the default is 64, the maximum 4096) and view from a base
  aligned to it. A `mapped_file` is page-aligned; a `std::vector<std::byte>` or a `std::string`
  guarantees only the alignment of `operator new`.

## What a view cannot do

- **No change.** `operator[]`, `erase`, `put` and the call operator do not compile on a view or a
  node, and the Payloads are `const`: `std::span<T>`, `T&` and `bin<T&>` do not compile either.
- **Resolution gives `const` nodes.** `view.at(p)` returns `doc_view_node const&` and
  `view.find(p)` returns `doc_view_node const*`, also on a non-`const` view.
- **No copy.** A `doc_view` is not copyable. To change the Document, convert it into a `bq::doc`
  (see below).
- **No Settings.** Settings decode only `bq::doc` and `bq::pmr::doc`.
- **No `bq::mux` view.** Only `bq::bqd.view` builds a view, and the Multiplexer reads and writes
  owning Documents only.
- **No Format read into a view.** `read<bq::doc_view>` does not compile.

## Write a view

Every static Format object writes a view or a node, with each Profile, to the same bytes as the
`bq::doc` converted from it. `bq::annotation::kind`, `bq::annotation::qualifier`,
`bq::format::yaml::anchor` and `bq::format::yaml::alias` also take a view node.

```cpp
std::string json;
bq::json.write(*view, std::ranges::subrange(std::back_inserter(json), std::unreachable_sentinel));
bq::json.write(view->at(bq::single("server"sv)), std::cout, bq::profile::native);
```

## Convert into a `bq::doc`

```cpp
bq::doc const doc(*view);                                   // the whole Document
bq::doc const server(view->at(bq::single("server"sv)));     // a subtree
bq::pmr::doc const in_arena(*view, &arena);                 // into an arena
```

The converting constructors of [`bq::tree`](tree.md#converting-between-tree-types) copy every Key
and Payload exactly, in Entry order. A view build plus a conversion costs about one direct read
into `bq::doc`: the copy does the allocations that the view skipped. So convert only when you need
to change the Document or to keep it after the input; to read, use the view.
