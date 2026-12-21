# `bq::traversal`

`#include <bq/traversal.hpp>`

Depth-first walks over a Tree and all its Descendants. Each walk calls your callbacks; it is not a
range.

```cpp
bq::traversal::pre(t, f);           // f before the Children of each Tree
bq::traversal::post(t, g);          // g after the Children of each Tree
bq::traversal::pre_post(t, f, g);   // both; use bq::noop for one side
```

```cpp
bq::traversal::pre(doc, [](auto const& node) {
    if (node.key() && *node.key() == "secrets") return bq::traversal::pre_result::prune;
    std::println("{:{}}{}", "", 2 * node.depth(), node.key() ? *node.key() : "<root>");
    return bq::traversal::pre_result::next;
});
```

## Visits

- The root is always visited, at depth 0, with `key() == nullptr` and `parent() == nullptr`. To
  skip it, test `!node.parent()`.
- Children are visited in the order of their Children container.
- `pre_post(t, f, g)` calls `f`, walks the Children, then calls `g`, for each Tree.
  [`bq::noop`](functional.md) is a callback that does nothing:
  `pre_post(t, bq::noop, g)` is `post(t, g)`.

## Callback results

| Callback | Returns | Meaning |
|---|---|---|
| pre | `void` | `next` |
| pre | `bq::traversal::pre_result::next` | visit the Children |
| pre | `bq::traversal::pre_result::prune` | skip the Children; the post callback of this Tree is still called |
| pre | `bq::traversal::pre_result::halt` | stop the walk |
| post | `void` | `next` |
| post | `bq::traversal::post_result::next` | continue |
| post | `bq::traversal::post_result::halt` | stop the walk |

A post callback cannot return `prune`. Another result type does not compile.

Each function returns a pointer to the Tree whose callback returned `halt`, or `nullptr` if the walk
finished:

```cpp
auto* hit = bq::traversal::pre(t, [](bq::doc const& n) {
    return n.as<int>(0) == 42 ? bq::traversal::pre_result::halt : bq::traversal::pre_result::next;
});
```

`prune` on the root skips every Descendant.

## The context `node`

Each callback receives one `bq::traversal::context<Tree> const&`:

| Member | Result |
|---|---|
| `node.tree()` | the Tree (`Tree&`, or `Tree const&` on a const Tree) |
| `node.key()` | `Key const*`; `nullptr` at the root. Does not compile for keyless Children |
| `node.depth()` | 0 at the root |
| `node.parent()` | the context of the parent; `nullptr` at the root |
| `node.index()` | the position among the siblings; 0 at the root |
| `node.to_path()` | an owning Path from the root to this Tree |
| `node.to_locator(shortest = false)` | owning Locator text from the root to this Tree |

- The context converts implicitly to `Tree&` (`Tree const&`), so a callback can take the Tree:
  `[](bq::doc& t) { … }`. A generic lambda (`auto const&`) receives the context.
- Follow `parent()` to get all ancestors:
  `for (auto const* at = &node; at; at = at->parent()) …`.
- A context and its parents are valid only during the callback. Contexts cannot be copied.
- `Tree` is the `bq::tree` base type: on a `bq::doc_view`, each Tree is a `bq::doc_view_node const`.

### `to_path()`

A Path with one Segment per level, which resolves to this Tree with `at`, `find` and `[]`:

| Children | Segment per level |
|---|---|
| keyed, random access (`bq::doc`, `bq::doc_view`) | `nth(key, i)`: `i` counts the earlier siblings with an equal Key |
| keyed, unique Keys, not random access (`std::map`) | `single(key)` |
| keyless, random access (`std::vector`) | `nth(i)` |

```cpp
bq::traversal::pre(t, [&](auto const& node) { assert(&t.at(node.to_path()) == &node.tree()); });
```

- The type is `bq::traversal::walk_path<Segment>`. It holds its Segments by value; it can outlive
  the walk. Like a Locator, it is one Segment that can lead several levels down, so it composes
  with other Segments: `t.at(node.to_path() / bq::single("port"))`.
- At the root the Path is empty: `at`, `find` and `[]` give the root, as for `bq::self`.
  `erase` with it erases nothing and returns `false`, because the root has no owning Entry.
- The ordinals are computed only when `to_path()` is called: each level counts the earlier
  siblings, so the cost is linear in their number.
- For other Children, `to_path()` does not compile.

### Dynamic Paths

`bq::traversal::walk_path<Segment>` also accepts `Segment = std::variant<...>` of Segments
(`single_segment<Key>`, `any_segment<Key>`, `nth_segment`, `nth_key_segment<Key>`,
`append_segment`, `prepend_segment`). Use it when the Segments of a Path are known only at run
time, for example from a binding.

`bq::dynamic_path<Key>` is the variant `walk_path` over all standard Segments with key type `Key`.
Its Segment type is `bq::dynamic_segment<Key>`:

```cpp
std::variant<bq::single_segment<Key>, bq::any_segment<Key>, bq::nth_segment,
             bq::nth_key_segment<Key>, bq::append_segment<Key>, bq::append_segment<>,
             bq::prepend_segment<Key>, bq::prepend_segment<>>
```

```cpp
bq::dynamic_path<std::string_view> const p({bq::single("net"sv), bq::append("port"sv)});
t.put(p, 80);                      // creates "port" at the end of "net"
t.find(p);                         // nullptr: creation_not_allowed
```

Use `std::string_view` as `Key` for literal keys: the factories make `bq::single("a")` a
`single_segment<std::string_view>`.

```cpp
using segment = std::variant<bq::single_segment<std::string_view>, bq::nth_segment>;
bq::traversal::walk_path<segment> const p({bq::single("item"sv), bq::nth(1)});
auto const& v = t.at(p);
```

The equal typed Path of a dynamic Path is the typed Path with the same Segments, for example
`bq::single("item") / bq::nth(1)` for the Path above.

- Each level resolves its active alternative with the same Resolution as that Segment in a typed
  Path. `at`, `find` and `erase` give the same result as the equal typed Path.
- On a miss, `at` throws `bq::resolution_error` with the same reason and logical depth as the
  equal typed Path (`missing`, `ambiguous`, `out_of_range`).
- `t[p]`, `put(p, …)` and `t(p, …)` create Entries as the equal typed Path. They create at `append`
  and `prepend` alternatives. They create at `single` and `any` alternatives on a miss. Errors
  (for example `exists`) and partial creation are the same.
- `at`, `find`, `erase` and `as` do not create. When they reach an `append` or `prepend`
  alternative, `at` throws `bq::resolution_error` with `creation_not_allowed` at the logical depth
  of that level. `find` returns `nullptr` (or the fallback), and `erase` returns `false`.
- For `at`, `find`, `erase` and `as`, the Path compiles only for Children where every selecting
  alternative resolves. These operations accept creating alternatives for all Children, so
  `bq::dynamic_path` works on a const Tree and on `bq::doc_view`. For example, a variant with
  `nth_key_segment` does not compile on `std::vector` Children.
- For `t[p]`, `put(p, …)` and `t(p, …)`, every alternative must also create in the Children, as in
  a typed Path. For example, a variant with `prepend_segment<Key>` does not compile in `t[p]` on
  `std::map` Children.
- It composes with other Segments: `p / bq::single("v")` and `bq::single("a") / p`. Error depths
  count the levels of all earlier Segments, as in a typed Path.
- A dynamic Path works with `bq::doc` and `bq::pmr::doc`. It works with `bq::doc_view` for read
  operations.
- Locators are not alternatives.

### `to_locator(bool shortest = false)`

Locator text of the same Path: components `key#i` joined by `/`, for example `item#1/v#0`. Keys
are escaped (`~0`, `~1`, `~2`, `~3` for `~`, `/`, `$`, `#`), so `t.at(bq::locator(text))`
resolves to the Tree. The result is a `std::basic_string` of the Key's character type.

- With `shortest = true`, a component is the bare Key when no sibling has the same Key, else
  `key#i`: `item#1/v` instead of `item#1/v#0`. Empty Keys follow the same rule (`a//b`, or `#1`).
  Both texts resolve to the same Tree.
- Only for Children where Locators work (see [Locators](path.md)).
- At the root the text is empty. Empty text is not a Locator of the root; use `to_path()`.

## Changes during the walk

- A callback can change the current Tree and its Descendants: its Payload and its own Children.
- A pre callback can add Children to the current Tree; the walk visits them, because it reads the
  Children after the pre callback returns.
- A callback must not change the Children of an ancestor, nor the siblings of the current Tree.

## Exceptions, temporaries, cost

- An exception from a callback passes through unchanged. Changes made before it stay.
- Calls on a temporary Tree are deleted: the result pointer would dangle.
- The walk is recursive. Each level holds one context on the call stack and allocates nothing. The
  recursion depth is the Tree depth, as for the Tree copy constructor.
- Works on all Trees, including `bq::doc`, `bq::pmr::doc`, `bq::doc_view`, and Trees with
  `std::map` or `std::vector` Children.
