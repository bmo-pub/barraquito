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
