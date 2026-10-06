# Paths and `resolve`

`#include <bq/tree.hpp>` (or `<bq/path.hpp>` for Paths alone)

A **Path** is a sequence of **Segments** that leads from a **Tree** to one of its
**Descendants**. Each Segment selects one **Entry** among a Tree's **Children**. To **Resolve** a
Path is to follow it to the Descendant, or to a miss.

```cpp
using namespace std::string_view_literals;
static constexpr auto timeout = bq::single("net"sv) / bq::single("timeout"sv);

bq::assoc_tree<int, std::string, string_hash, std::equal_to<>> config = load();
int& seconds = config.resolve(timeout).payload();          // throws bq::path_error on a miss
auto* item = config.resolve(bq::nth("item", -1), nullptr); // nullptr on a miss
```

## Segments

| Segment          | Selects                                                          | Children need                     |
|------------------|------------------------------------------------------------------|-----------------------------------|
| `bq::any(k)`     | any Entry with key `k` (which duplicate is unspecified)          | `find`                            |
| `bq::single(k)`  | the only Entry with key `k`; two or more is `ambiguous`          | `equal_range`                     |
| `bq::nth(i)`     | the Entry at position `i`; negative `i` counts from the end      | random access                     |
| `bq::nth(k, i)`  | the `i`-th Entry with key `k` in sequence order; negative from the end | `equal_range`, random access, `key_eq`¹ |

¹ `key_eq` is not needed when `equal_range` returns the Children's own iterators (sorted
Children such as `std::flat_multimap`): then the Entries with the key are adjacent in sequence
order.

- Keys are stored by value (decayed). Pass `std::string_view` or `std::ref` to avoid copies. Lookup
  is heterogeneous when the Children support it.
- The iterators of `equal_range` must be explicitly convertible to the Children's iterator
  (`std::map` and `bq::ordered_multimap` satisfy this).
- An Entry maps to its Tree as `.second` for pair elements, or directly for plain Children.

## Paths

- Build Paths with `operator/`: `bq::single("a") / bq::any("b") / bq::nth(2)`. One Segment alone is
  a Path. `operator/` is defined only for `bq` Segments and Paths.
- A Path has at least one Segment: `bq::path<>` does not compile.
- Paths and Segments are `constexpr` and can be named constants.
- The Path type is `bq::path<Segments...>`; its length is fixed at compile time.

## `resolve`

- `t.resolve(p)` returns the Descendant and throws `bq::path_error` on a miss. The reference
  follows the tree: `T&`, `T const&`, or `T&&` for a temporary tree, so
  `auto sub = make_tree().resolve(p);` moves the Descendant out.
- `t.resolve(p, fallback)` returns `T*`: the Descendant, or `fallback` on a miss. `nullptr`,
  `&fallback` and (for a const tree) `&const_fallback` all work. It is deleted for a temporary
  tree, because the pointer would dangle; name the tree first.
- Constness follows the tree. A Path that has a Segment the Children cannot do does not compile.

## `bq::path_error`

Derived from `std::out_of_range`. `depth()` is the number of Segments resolved before the failure
(0 when the first Segment fails). `reason()` is a `bq::path_reason`:

- `missing`: no Entry has the key.
- `ambiguous`: `single` found two or more Entries.
- `out_of_range`: the index is outside `[-n, n)`, where `n` is the number of Children (`nth(i)`) or
  of Entries with the key (`nth(k, i)`).

It holds no keys, because keys may not be printable.

## Cost

- `any`: one `find`. `single`: `equal_range` plus a check for a second match.
  `nth(i)`: O(1).
- `nth(k, i)` on sorted Children: one `equal_range`, then O(1).
- `nth(k, i)` on other Children: for `i` of 0 and -1, one pass over the duplicates. Other `i`: a
  scan from the front (or the back for negative `i`) that stops at the match.
- Nothing allocates, except the message of a thrown `bq::path_error`.
