# Paths: `at`, `find`, `[]` and `erase`

`#include <bq/tree.hpp>` (or `<bq/path.hpp>` for Paths alone)

A **Path** is a sequence of **Segments** that leads from a **Tree** to one of its
**Descendants**. Each Segment selects one **Entry** among a Tree's **Children**. To resolve a
Path is to follow it to the Descendant, or to a miss.

```cpp
using namespace std::string_view_literals;
static constexpr auto timeout = bq::single("net"sv) / bq::single("timeout"sv);

bq::assoc_tree<int, std::string, string_hash, std::equal_to<>> config = load();
int& seconds = config.at(timeout).payload();               // throws bq::path_error on a miss
auto* item = config.find(bq::nth("item", -1));             // nullptr on a miss
config[bq::single("net"sv) / bq::single("retries"sv)].payload() = 3;  // creates on a miss
config[bq::append("item"sv)].payload() = 13;               // always adds a new Entry
config.erase(bq::nth("item", 0));                          // false on a miss
```

## Segments

| Segment          | Selects                                                          | Children need                     |
|------------------|------------------------------------------------------------------|-----------------------------------|
| `bq::any(k)`     | any Entry with key `k` (which duplicate is unspecified)          | `find`                            |
| `bq::single(k)`  | the only Entry with key `k`; two or more is `ambiguous`          | `equal_range`                     |
| `bq::nth(i)`     | the Entry at position `i`; negative `i` counts from the end      | random access                     |
| `bq::nth(k, i)`  | the `i`-th Entry with key `k` in sequence order; negative from the end | `equal_range`, random access, `key_eq`¹ |
| `bq::append(k)`  | a new Entry with key `k` at the end (a hint where the Children control the order) | map-like Children |
| `bq::prepend(k)` | a new Entry with key `k` at the start                            | map-like, sequence-ordered Children |
| `bq::append()`   | a new Entry at the end; on map-like Children its key is value-initialised | sequence-ordered Children |
| `bq::prepend()`  | a new Entry at the start; on map-like Children its key is value-initialised | sequence-ordered Children |

¹ `key_eq` is not needed when `equal_range` returns the Children's own iterators (sorted
Children such as `std::flat_multimap`): then the Entries with the key are adjacent in sequence
order.

- Keys are stored by value (decayed). Pass `std::string_view` or `std::ref` to borrow a key instead
  of copying it; the borrowed key must outlive the Segment. Lookup is heterogeneous when the
  Children support it.
- The iterators of `equal_range` must be explicitly convertible to the Children's iterator
  (`std::map` and `bq::ordered_multimap` satisfy this).
- An Entry maps to its Tree as `.second` for pair elements, or directly for plain Children.
- Sequence-ordered Children keep Entries in the order they are added (`std::vector`, `std::list`,
  `bq::ordered_multimap`, `bq::ordered_map`). `std::map`, `std::unordered_map` and `flat_map`
  control the order themselves.
- `append` and `prepend` are creating Segments: they are valid only in `t[p]`. In `at`, `find` and
  `erase` they do not compile.

## Paths

- Build Paths with `operator/`: `bq::single("a") / bq::any("b") / bq::nth(2)`, or directly:
  `bq::path{bq::single("a"), bq::any("b"), bq::nth(2)}`. One Segment alone is a Path. `operator/`
  is defined only for `bq` Segments and Paths.
- A Path owns its Segments. `operator/` and `bq::path{...}` copy lvalue operands and move rvalue
  operands, so a named Path or Segment stays usable and independent of the result.
- A Path has at least one Segment: `bq::path<>` does not compile.
- Paths and Segments are `constexpr` and can be named constants.
- The Path type is `bq::path<Segments...>`; its length is fixed at compile time.

## `at` and `find`

- `t.at(p)` returns the Descendant and throws `bq::path_error` on a miss. The reference follows the
  tree: `T&`, `T const&`, or `T&&` for a temporary tree, so `auto sub = make_tree().at(p);` moves
  the Descendant out.
- `t.find(p)` returns `T*`: the Descendant, or `nullptr` on a miss. `t.find(p, fallback)` returns
  `fallback` instead; `&fallback` and (for a const tree) `&const_fallback` work. `find` is deleted
  for a temporary tree, because the pointer would dangle; name the tree first.
- Constness follows the tree. A Path that has a Segment the Children cannot do does not compile.

## `t[p]`: resolve or create

`t[p]` resolves `p` and creates the Entries that are missing. It returns a reference to the Tree it
reached, `T&`, or `T&&` for a temporary tree. It does not compile on a const tree, and it needs a
default-constructible Payload.

| Segment          | 0 matches          | 1 match | 2 or more matches |
|------------------|--------------------|---------|-------------------|
| `any(k)`         | creates            | selects | selects any one   |
| `single(k)`      | creates            | selects | `ambiguous`       |
| `nth(i)`         | `out_of_range`     | selects or `out_of_range` | selects or `out_of_range` |
| `nth(k, i)`      | `missing`          | selects or `out_of_range` | selects or `out_of_range` |
| `append`, `prepend` | always create a new Entry; `exists` if the key is in unique-key Children (`std::map`, `std::unordered_map`, `bq::ordered_map`) | | |

- `any` and `single` create at the end (a hint for sorted or hashed Children). `nth` never creates.
- In `t[p]`, `any(k)` and `single(k)` also need Children that can insert an Entry with key `k`;
  otherwise `t[p]` does not compile.
- A created Tree has a value-initialised Payload, empty Children and the parent's allocator.
- `t[p] = x` creates or replaces.
- **Strong guarantee for the creation.** `t[p]` resolves as far as the Path goes, builds the missing
  part as a detached chain of Trees, and attaches it with one insertion at the deepest existing
  Tree. If a Segment fails or a Payload constructor throws, the tree is unchanged. The final
  insertion has the Children's own guarantee: strong for node-based Children (`std::list`,
  `std::map`, `bq::ordered_multimap`) and at the end of a `std::vector`, but an insertion before the
  end of vector-like Children (`prepend`) is strong only when the Payload's move operations do not
  throw. The assignment in `t[p] = x` is not covered: if it throws, the new Entry keeps a
  value-initialised Tree.
- `t[p]` can throw `bq::path_error` (`ambiguous`, `out_of_range`, `missing`, `exists`), unlike
  `std::map::operator[]`.

## `erase`

`bool t.erase(p)` removes the one Entry selected by the last Segment and returns `true`. On a miss
at any depth (`missing`, `ambiguous`, `out_of_range`) it returns `false` and does not throw. With
`any(k)` and duplicates it removes one of them (which one is unspecified). To remove every Entry
with a key, use `children().erase(k)`. It does not compile on a const tree.

## References and copies

- **Stability.** There is no guarantee beyond the Children's own invalidation rules. For example,
  `t[p]` or `erase` on `std::vector` Children can invalidate references to sibling Trees and their
  Descendants.
- **Copy** a Descendant through a temporary: `auto v = t.at(p); t[q] = std::move(v);`.
  **Move** it: the same, then `t.erase(p)`.
- `t[q] = t.at(p)` is undefined behaviour with `std::vector` Children: creating along `q` can
  reallocate and leave the reference from `at(p)` dangling.

## `bq::path_error`

Derived from `std::out_of_range`. `depth()` is the number of Segments resolved before the failure
(0 when the first Segment fails). `reason()` is a `bq::path_reason`:

- `missing`: no Entry has the key.
- `ambiguous`: `single` found two or more Entries.
- `out_of_range`: the index is outside `[-n, n)`, where `n` is the number of Children (`nth(i)`) or
  of Entries with the key (`nth(k, i)`).
- `exists`: `append(k)` or `prepend(k)` in unique-key Children that already have the key.

It holds no keys, because keys may not be printable.

## Cost

- `any`: one `find`. `single`: `equal_range` plus a check for a second match.
  `nth(i)`: O(1).
- `nth(k, i)` on sorted Children: one `equal_range`, then O(1).
- `nth(k, i)` on other Children: for `i` of 0 and -1, one pass over the duplicates. Other `i`: a
  scan from the front (or the back for negative `i`) that stops at the match.
- `at`, `find`, `erase` and `t[p]` copy no Segment or key: one Segment and a Path cost the same.
  The path handling allocates nothing, except the message of a thrown `bq::path_error`. The
  Children's own lookup can still convert a key or allocate (for example, a `char const*` key
  looked up in `std::string` Children without heterogeneous lookup builds a `std::string`).
- `t[p]` costs the resolution, plus the construction of each missing Tree and one insertion. Each
  created Entry copies (or converts) its key into the Children, also when `p` is a temporary; the
  Path keeps its keys. On unique-key Children, `append(k)` and `prepend(k)` add one `find`.
- Construction: `bq::path{...}` copies each lvalue Segment once and moves each rvalue Segment once.
  `a / b` does the same for the Segments of `a` and `b`; in a chain `a / b / c`, the Segments of
  each intermediate Path are moved again into the next one. Segment factories (`bq::any(k)`, …)
  copy an lvalue key and move an rvalue key.
