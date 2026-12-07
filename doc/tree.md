# `bq::tree`

`#include <bq/tree.hpp>`

A **Tree** is a container adaptor: it carries a single **Payload** and a container of child
trees (its **Children**). The container is chosen by the user and exposed as-is.

```cpp
bq::tree<int> numbers{1, {bq::tree<int>{2}, bq::tree<int>{3}}};   // std::vector children
numbers.children().emplace_back(4);

template <class T> using dict = std::unordered_map<std::string, T>;
bq::tree<std::string, dict> config("root");
config.children()["server"].children().try_emplace("port", "8080");
```

`Children` is any template taking the child type. Templates whose remaining parameters have
defaults (`std::vector`, [`bq::compact_vector`](compact_vector.md), `std::list`,
`std::forward_list`) can be passed directly; anything else needs an alias such as `dict` above.
`bq::compact_vector` makes every Tree at least one word smaller than `std::vector` does.

Resolve, create and erase a **Descendant** at a **Path** with `at`, `find`, `[]` and `erase`
(see `path.md`):

```cpp
config.at(bq::any("server") / bq::any("port")).payload();   // throws bq::resolution_error on a miss
config[bq::any("server") / bq::any("host")].payload() = "localhost";   // creates on a miss
config.erase(bq::any("server") / bq::any("port"));
```

## Children at a Path

| Call | Result | On a miss |
|---|---|---|
| `t.children(p)` | `children_type&` (`const&` on a const Tree) | throws `bq::resolution_error` |
| `t.children(p, bq::empty)` | `children_type const&` | a static empty Children object |
| `t.children(p, fallback)` | `children_type const&` | `fallback` |
| `t.find(p, bq::empty)` | `Tree const*` | a static empty Tree |

```cpp
for (auto const& sink : profile.children("Sinks"_loc, bq::empty) | std::views::values) …
```

- `bq::empty` is a tag object. Only the fallback positions above accept it.
- There is one static empty object per type. It is `const` and shared, so it is safe to read from
  many threads. `pmr` types use the default resource; nothing allocates into the object.
- The fallback forms return `const` even on a mutable Tree, so that a caller cannot change the
  shared empty object or `fallback`.
- These members do not compile on a temporary Tree, or with a temporary `fallback`, because the
  result would dangle. Name the Tree and the fallback first.

## Keys and Children as ranges

Entries are `std::pair<Key const, Tree>`, so `std::views::keys` and `std::views::values` work on
Children, on read-only Children and on the result of `equal_range`:

```cpp
for (bq::doc& sub : d.children() | std::views::values) …
for (auto const& key : d.children() | std::views::keys) …
for (auto& sub : d.children().equal_range("item") | std::views::values) …
for (auto& [key, sub] : d.children()) …
```

Read the Payloads of a Tree range as typed values with
[`bq::views::as<T>`](views.md#typed-payloads-bqviewsast):

```cpp
for (int port : d.children("ports"_loc, bq::empty) | std::views::values | bq::views::as<int>) …
```

Read or replace a Payload with `as<T>()` and `put()`, at the root or at a Path.
See [Payload conversion](payload_conversion.md) for read policies, built-in binary/text
codecs and ownership, and [Codecs](structural_conversion.md) for custom codecs and
representations that span Payload and Descendants.

## Compose a Tree inline

`t(path)` and `t(path, arg)` act at `path` and return `t` itself (`Tree&`, or
`Tree&&` for a temporary), so successive calls write siblings:

```cpp
auto cfg = bq::doc{}
    (bq::self, "configuration")
    (bq::single("name"), "barraquito")
    (bq::single("server"), bq::doc{}
        (bq::self, "server settings")
        (bq::single("port"), 8080))
    (bq::append("item"), 1)
    (bq::append("item"), 2);
```

| Call | Effect at the target |
|---|---|
| `t(p)` | `t[p]`: resolve or create; an existing target is unchanged |
| `t(p, value)` | `t.put(p, value)`: encode through the value's Codec; scalar codecs keep Children |
| `t(p, tree)` | `t[p] = tree`: replace Payload and Children; the Entry key is kept |
| `t(p, opt)` | `std::optional`: `t(p, *opt)` if engaged, else nothing |
| `t(p, ptr)` | `Tree*` or `Tree const*`: `t(p, *ptr)` as a copy if not null, else nothing |

- The third form applies when the argument's type, without cv/ref, is exactly the Tree type, even if
  a codec could encode it. Use `t.put(p, tree)` to encode a Tree. The argument is assigned by
  ordinary assignment and its allocator rules: a mutable rvalue is moved, anything else is copied,
  and the call compiles only if that assignment does. A move-only Tree needs a mutable rvalue.
- The last two forms take the results of `as<T>(p, std::nullopt)` and `find(p)`, so a chain can
  copy values that can be missing:
  `t(bq::single("port"), user.as<int>(bq::single("port"), std::nullopt))`. They apply even if a
  codec could encode the optional or the pointer.
  - An engaged optional forwards its value with the optional's value category. An optional
    `std::reference_wrapper` forwards the referred-to object. A pointee is always copied.
  - An absent value does not resolve the Path: no Entry is created, and Locator text is not
    checked.
  - The call compiles only if the forwarded call compiles. Pointers to other types, for example
    `char const*`, are encoded as values.
- Each call has the guarantees of the operation it forwards to. Earlier calls in a chain stay
  applied if a later one throws. A failing call can leave Entries that its Resolution created
  before the failure (see [`t[p]`](path.md#tp-resolve-or-create)).
- Write inputs, including a pointee, must stay valid during the call. To replace `t` with one of
  its Descendants, detach it first: `auto d = std::move(t.at(p)); t(bq::self, std::move(d));`.
- A reference bound to a chain on a temporary dangles; materialize it: `auto cfg = bq::doc{}(...);`.

## Build a Tree from a description

`#include <bq/make_tree.hpp>` (`bq::make_doc` is in `<bq/doc.hpp>`)

A **Tree initializer** builds a Tree from nested braces. Each operation forwards to the
call operator above. Encoding, replacement, optional sources, Resolution and failures are
the same as in a chain.

```cpp
auto d = bq::make_doc({
    {"server", {
        {"host", "localhost"},
        {"port", 8080}
    }},
    {"server", {
        {"host", "backup"},
        {"port", 8081}
    }},
    {"items"_loc, {
        {bq::append(), "first"}
    }},
    {"defaults"_loc, other_doc},
    {bq::self, ""}
});

auto t = bq::make_tree<Tree>({...});              // Tree must be default-constructible
auto p = bq::make_tree<Tree>(alloc, {...});       // Tree(alloc), then the operations
```

```text
description := operation...
operation   := {selector}
             | {selector, value}
             | {selector, { description }}
```

| Operation | Effect |
|---|---|
| `{s, value}` | `t(s, value)` |
| `{s, { ... }}` | resolve or create `t[s]` once, then apply the nested operations to it |
| `{s}`, `{s, {}}` | `t[s]`: resolve or create, write nothing |

- Operations apply in source order. `make_doc` is `make_tree<bq::doc>`. For a `pmr` Document,
  `bq::pmr::make_doc(allocator, {...})` is `make_tree<bq::pmr::doc>(allocator, {...})` (see
  `doc.md`).
- A Path or Segment, including `bq::self`, is used as written. Any other first element is a
  **Key** and means `bq::append(key)`. Bare text is one Key, never Locator syntax: `"a/b"`
  appends one Entry with key `a/b`. `"a/b"_loc` navigates.
- A Key appends, so repeated `{"item", ...}` operations create separate Entries.
  Repeated `{"item"_loc, ...}` operations update one Entry. A later operation keeps the
  content that it does not mention. Unique-key Children reject a duplicate append with
  `bq::resolution_errc::exists`. Sequences take only a keyless `bq::append()`.
- A second element written as braces is always a nested description. To pass a value written
  as a brace list, name its type: `{"a", std::vector<int>{1, 2}}`. `{"a", {1, 2}}` does not
  compile.
- An operation that the call operator would reject does not compile. Examples: a Path that
  cannot be resolved for writing, a value without a codec, or a creating Path on a Tree
  without a default-initializable Payload.
- The description is used during the call only. Arguments, including borrowed keys, must stay
  valid until the call returns. Do not keep a description to apply it later.
- If an operation throws, the exception propagates unchanged and the partly built Tree is
  destroyed.

## Merge a Tree

`destination.merge(source)` combines `source` into `destination` and returns `destination`
(`Tree&`). A **Merge** replaces the Payload and combines **Children** by key, recursively:

```cpp
// destination = D[a: A[x: X], b: B]
// source      = S[a: Q[y: Y], c: C]
destination.merge(source);              // S[a: Q[x: X, y: Y], b: B, c: C]
destination.merge(std::move(source));   // the same, moving from source
destination.at(bq::single("a")).merge(source);    // into an existing Descendant
destination[bq::single("n")].merge(source);       // resolve or create, then merge
```

At each pair of Trees being merged:

1. The destination Payload is assigned from the source Payload, also at the receiving Tree and
   when the Tree has Children. Empty Payloads are values: they replace, too.
2. Source Entries are processed in the source's iteration order. For each one, the destination
   Children are searched with their own key equivalence:
   - no match: the whole source Entry (key, Payload, Children) is inserted;
   - one match: the source child is merged into it, and the destination key is kept;
   - several matches: `bq::merge_error` with `bq::merge_errc::ambiguous_destination`.
3. Destination-only Entries are kept. An empty source does not clear destination Children.

- **Validation stops where merging stops.** Repeated equivalent keys in source Children that are
  merged throw `bq::merge_errc::repeated_source_key`, even when the destination has no such key.
  A branch inserted whole is not inspected, so it may contain duplicate keys. Destination
  duplicates throw only when a source Entry matches them.
- **Errors.** `bq::merge_error` (a `std::runtime_error`) has `reason()` and `depth()`: the depth
  of the Children being processed, `0` for the receiving Tree's Children. Keys are not part of the
  message.
- **Not transactional.** Merge changes the destination as it goes. After any exception, including
  allocation, Payload assignment and key operations, earlier replacements and insertions remain;
  a Payload can already be replaced when an ambiguity in its Children is found. A moved-from
  source can be partly consumed.
- **Ownership.** An lvalue source is copied and not changed. An rvalue source stays valid, but its
  contents are unspecified. Entries are added through the destination Children's own insertion,
  so they use the destination's allocator, as with assignment.
- **Order follows the Children.** Sequence-ordered Children (`bq::ordered_multimap`,
  `bq::ordered_map`) keep existing positions and append new Entries in source order. `std::map`
  keeps comparator order. Unordered containers keep their own unspecified order and rehash rules.
- **Requirements.** Merge compiles for keyed Children that have `key_type` and `equal_range`
  and can append an Entry (`emplace_back` or `emplace_hint`), when the Payload is assignable and
  the Tree constructible from the source. Sequence-only Children such
  as `std::vector` are not supported. A default-constructible Payload is not required, but
  `t[p].merge(s)` keeps the requirements of `t[p]`.
- **Preconditions.** Source and destination must not overlap: to merge a Tree into itself, into a
  Descendant, or from a Descendant, merge a copy. Source and destination Children must agree on
  which keys are equivalent; their comparator or hash objects need not be identical. Neither is
  checked.
- **Cost.** Each traversed level does one destination lookup per source Entry, and one source
  lookup too unless the Children have unique keys, plus Payload assignments and the copies or
  moves of inserted branches. With hashed Children that is linear in the source Entries; `std::map` lookups are logarithmic, and small unindexed
  `bq::ordered_multimap`s scan.

## Which containers work

| Children | Works |
|---|---|
| `std::vector`, `std::list`, `std::forward_list` | yes (guaranteed) |
| `bq::compact_vector` (see [`compact_vector.md`](compact_vector.md)) | yes (guaranteed) |
| `std::map`, `std::set`, unordered containers | yes (works on libstdc++, libc++) |
| Boost.Container (`vector`, `deque`, `map`, `flat_map`, …) | yes (documented by Boost) |
| `bq::ordered_multimap`, `bq::ordered_map` (see `ordered_multimap.md`, `doc.md`) | yes (guaranteed) |
| `std::deque` | **no** on libc++ |
| Boost.MultiIndex, `std::array`, `small_vector`, `static_vector` | **no** |

To use a container from the last two rows, write your own `Children` template that wraps it.

## Children requirements

`Children<tree>` is instantiated while `tree` is still incomplete, so `Children` must:

- **Accept an incomplete element type.** Containers that need `sizeof(T)` in their class
  definition (inline storage, block sizes) must be held indirectly, for example behind an owning
  pointer.
- **Optionally be allocator-aware.** The tree takes allocators only when
  `std::uses_allocator_v<Children<tree>, Alloc>` is true, and forwards them through the
  uses-allocator protocol.
- **Preferably move without throwing.** The tree's move constructor is `noexcept` exactly when both
  the Payload's and the children's are (see below).

## Resolution on derived and read-only trees

- Members that resolve Paths (`at`, `find`, `children(p)`, `as(p)`, `as(p, policy)` and the
  conditional forms) resolve on the `bq::tree` base of the object, with the object's constness
  and value category. So a class derived from `bq::tree`, such as `bq::doc_view`, has them too.
  `at` and `find` return the base type: `view.at(p)` is a `bq::doc_view_node const&`.
- **Read-only Children** are Children whose iterator gives `const` Entries (`bq::view_children`).
  Resolution on them gives `const` Trees, also on a non-`const` tree, and the members that
  create, write or erase (`t[p]`, `erase`, `put(p, v)`, `t(p, …)`) do not compile.

## Converting between tree types

A tree converts exactly into a tree of another type through explicit constructors:

```cpp
bq::doc copy(view);                              // bq::doc_view -> bq::doc
bq::doc part(view.at(bq::locator("server")));    // a subtree
bq::pmr::doc in_arena(doc, &arena);              // bq::doc -> bq::pmr::doc, all in the arena
bq::doc back(in_arena);                          // bq::pmr::doc -> bq::doc
```

- `explicit tree(source)` and `tree(source, alloc)` take any `bq::tree` of another type, or a class
  derived from one (such as `bq::doc_view`).
- **Requirements.** The Payload constructs explicitly from the source Payload. Both Children types
  are map-like, and the Key constructs explicitly from the source Key, or both are sequences. The
  target Children have `emplace_back`, so a view is never a destination:
  `bq::doc_view_node(doc)` does not compile.
- **Copy.** The constructor copies the Payload, then each level in sequence order. It keeps repeated
  Keys and the Payload bytes, and reserves each level exactly when the Children have `reserve`.
  With an allocator, every Key, Payload and child is built by uses-allocator construction.
- `children.emplace_back(key, node)` with a node of another tree type is a deep copy, like a
  same-type copy.
- The copy recurses once per level, like a same-type copy.

## Allocators

When `Children` is allocator-aware, so is the tree, following `std::stack`: constructors take the
allocator last, `std::uses_allocator` is specialized, and `get_allocator()` returns the children's
allocator. Payloads that use allocators receive it too.

```cpp
std::pmr::monotonic_buffer_resource arena;
template <class T> using pvec = std::pmr::vector<T>;
bq::tree<std::pmr::string, pvec> doc(&arena);   // every child and payload allocates from arena
```

- A plain copy allocates from the **default resource**, as standard pmr containers do. Copy into an
  arena explicitly: `tree copy(doc, &arena);`.
- The tree never owns its memory resource; keep the arena alive longer than every tree using it.
- Swapping trees whose allocators differ is undefined behaviour, as for standard containers.

## Things to know

- **Moves follow the Payload and the container.** The move constructor is `noexcept` exactly when
  both the Payload's and the container's are. Among containers, only `std::vector` guarantees it;
  otherwise a growing `std::vector<tree>` may copy each Tree with all its Descendants instead of
  moving it. The test suite warns per toolchain (`--log_level=warning`). Measured with an `int`
  Payload:

  | Children | libstdc++ | libc++ | MSVC |
  |---|---|---|---|
  | `std::vector`, `std::forward_list` | nothrow | nothrow | nothrow |
  | `std::list`, `std::map`, `std::unordered_map` | nothrow | nothrow | **may throw** |
- **Creation is not transactional.** `t[p]` and Path writes insert missing Entries as they go. If
  they throw, the Entries created before the failure stay, and those insertions follow the
  Children's invalidation rules (see [`t[p]`](path.md#tp-resolve-or-create)).
- **Depth is limited by the stack.** Destruction, copy, `==` and `merge` recurse once per level.
  Code that builds trees from untrusted input must limit depth.
- **No ordering.** Trees support `==` and `!=` only.
- **No parent links.** A tree knows neither its parent nor its own key or index.
