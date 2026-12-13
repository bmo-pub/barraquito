# Walk every Entry of a Document

Use this guide to visit all Entries of a Document: to search, to collect statistics, to change
values everywhere, or to print the structure.

## Visit each Tree before its Children

```cpp
#include <bq/doc.hpp>
#include <bq/traversal.hpp>

std::size_t bytes = 0;
bq::traversal::pre(d, [&](auto const& node) {
    bytes += node.tree().payload().size();
    std::cout << node.to_locator(true) << " depth " << node.depth() << '\n';
});
```

The callback gets a context `node`:

| Member | Gives |
|---|---|
| `node.tree()` | the Tree |
| `node.key()` | a pointer to the Key; `nullptr` at the root |
| `node.depth()` | 0 at the root |
| `node.parent()` | the context of the parent; `nullptr` at the root |
| `node.to_locator(true)` | the shortest Locator text from the root, for example `a/b` |
| `node.to_path()` | a Path from the root, for `at`, `find` and `[]` |

The root is visited too, with an empty Locator. To skip it, test `!node.parent()`.

## Skip a branch

Return `prune` to skip the Children of a Tree:

```cpp
bq::traversal::pre(d, [&](auto const& node) {
    if (node.key() && *node.key() == "secret") {
        return bq::traversal::pre_result::prune;
    }
    // …
    return bq::traversal::pre_result::next;
});
```

## Stop at the first match

Return `halt`. The walk returns a pointer to the Tree where it stopped, or `nullptr`:

```cpp
bq::doc const* hit = bq::traversal::pre(d, [](bq::doc const& t) {
    return t.as<int>(0) == 22 ? bq::traversal::pre_result::halt
                              : bq::traversal::pre_result::next;
});
```

A callback that takes `bq::doc const&` gets the Tree directly instead of the context.

## Visit each Tree after its Children

Use `post` to compute values from the Children first, for example a size per branch. Use
`pre_post` with `bq::noop` for one side (`<bq/functional.hpp>`):

```cpp
std::size_t leaves = 0;
bq::traversal::pre_post(d, bq::noop, [&](bq::doc const& t) { leaves += t.children().empty(); });
```

## Change the Document during the walk

A callback can change the current Tree: its Payload and its own Children. A `pre` callback can add
Children, and the walk visits them. Do not change the siblings or the ancestors of the current Tree.

## Related

- [Traversal](../../reference/api/traversal.md)
- `bqt --ref 0` prints the structure of a file with its Payload sizes; see
  [Edit large Documents as text with `bqt`](../bqt/dereference-payloads.md).
