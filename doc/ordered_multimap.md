# `bq::ordered_multimap` and `bq::ordered_map`

`#include <bq/ordered_multimap.hpp>`

An **Ordered Multimap** is a sequence of key–value pairs kept in the order you choose (never
sorted), with duplicate keys allowed and lookup by key. An **Ordered Map** is the same with unique
keys.

```cpp
bq::ordered_multimap<std::string, int> headers;
headers.emplace_back("accept", 1);
headers.emplace(headers.begin(), "host", 2);   // insert at any position
headers.emplace_back("accept", 3);             // duplicates are kept

headers[0].first;                              // "host": operator[] and at() are positional
headers.count("accept");                       // 2
for (auto& [key, value] : headers.equal_range("accept")) { /* both entries, any order */ }
headers.rekey(headers.begin(), "server");      // change a key in place
```

Template parameters: `Key, Mapped, Hash = std::hash<Key>, KeyEqual = std::equal_to<Key>,
Allocator = std::allocator<std::pair<const Key, Mapped>>, std::size_t IndexThreshold = 16`.

## Interface

- **By position**, like `std::vector`: random-access iterators, `operator[]`, `at`, `front`,
  `back`, `emplace(pos, key, args…)`, `insert(pos, value)`, `insert(pos, first, last)`,
  `emplace_back(key, args…)`, `push_back`, `pop_back`, `erase(pos)`, `erase(first, last)`,
  `reserve`, `capacity`, `shrink_to_fit`, `clear`.
- **By key**: `find` returns a positional iterator (or `end()`); `equal_range` returns a
  `std::ranges::subrange` of forward `key_iterator`s, which convert explicitly to positional
  iterators (`iterator(key_it)`, O(1); `key_it` must not be the end of the range);
  `find_nth(key, n)` returns a positional iterator to the `n`th element with `key` in sequence
  order, or `end()` if the key is absent or has too few elements (`n` is a signed
  `difference_type`: `0` is the first, `-1` the last, other negative values count from the end);
  `count`,
  `contains`, `erase(key)` returning the number erased, `rekey(pos, key)`. With transparent
  `Hash` and `KeyEqual` these accept any key type the functors accept (for example
  `std::string_view` for `std::string` keys).
- **Common**: `swap`, `==` (compares the sequences in order), `get_allocator`, `hash_function`,
  `key_eq`.

`bq::ordered_map` differs only in insertion and `rekey`:

| | `ordered_multimap` | `ordered_map` |
|---|---|---|
| `emplace`, `insert(pos, value)` | `iterator` | `pair<iterator, bool>`; no insert if the key exists |
| `emplace_back` | `reference` | `pair<iterator, bool>` |
| `push_back` | `void` | `pair<iterator, bool>` |
| `try_emplace(pos, key, args…)` | — | `pair<iterator, bool>`; `args` untouched if the key exists |
| `rekey` | `void` | `bool`; `false` and no change if another element has the key |
| `insert(pos, first, last)` | inserts all | skips keys already present |

## Recursive types

`Mapped` may be incomplete where the container is declared, so it can hold its own type and serve
as `bq::tree` children:

```cpp
struct node { bq::ordered_multimap<std::string, node> children; };
```

For a `bq::tree` with `ordered_multimap` children, use `bq::assoc_tree` (see `doc.md`).

## Stability

References and pointers to an element stay valid until that element is erased: inserting,
erasing, `rekey`, `reserve`, `shrink_to_fit` and moving the container do not move elements.
`rekey` keeps the element at the same address.

Positional iterators follow the `std::vector` rules:

- An insert without reallocation keeps the iterators before the insert position. An insert
  reallocates when `size() == capacity()` before the insert.
- An insert with reallocation invalidates all iterators.
- An erase keeps the iterators before the first erased element.
- `reserve` and `shrink_to_fit` that reallocate invalidate all iterators.
- Every insert and erase invalidates `end()`.
- `rekey` keeps all iterators valid. Swap and move with equal or propagating allocators also keep
  all iterators valid; the iterators then refer to the other container.

A move with an unequal allocator that does not propagate (an allocator-extended move, or move
assignment) moves each element into a new node instead: iterators and references into the source
are invalidated, and the source is left valid but unspecified.

Key iterators are a lookup result, not a position: a range returned by `equal_range` is valid only
until the container is next modified, moved or swapped. To keep an element across such a change,
keep a reference to it. Or convert its key iterator to a positional iterator first; the
positional iterator then follows the rules above.

## Lookup cost and the index

Each element stores the hash of its key. Up to `IndexThreshold` elements, lookup is a linear scan
that compares hashes first. The insert that takes the size past the threshold builds a hash index
(Boost.Intrusive); it is kept until `clear()`, also when erasing brings the size back down. Which
duplicate `find` returns may change when the index is built; the order within `equal_range` is
unspecified. `find_nth(key, n)` always counts in sequence order. When the hash index exists,
`n == 0` and `n == -1` visit only the elements with `key`. Other values of `n`, and all values
without the hash index, scan the sequence: forward for `n >= 0`, backward for `n < 0`. It
allocates nothing.

## Memory

An empty container is three pointers (24 bytes on 64-bit, with empty functors and allocator) and
allocates nothing. Each element is one allocation (the pair plus three words). The positions
array grows by 1.5×; the index adds a bucket array (one word per bucket, load factor at most 1)
once built.

## Allocators

Allocator-aware like the standard containers: allocator-extended copy and move constructors,
`propagate_on_container_*`, and keys and values constructed with uses-allocator construction, so
`std::pmr` arenas reach every key and value. As with standard containers, a plain copy of a pmr
container uses the default resource. Allocators with fancy pointers are not supported.

Swapping containers whose allocators compare unequal and do not propagate on swap is undefined
behaviour, as for standard containers.

## Exception guarantees

- **Strong**: single-element `emplace`, `insert`, `emplace_back`, `push_back`, `try_emplace`;
  `rekey`; an insert that builds the index (on failure the element is not inserted and no index
  exists); copy assignment, except as below.
- **Never throws**: `erase` by position or range, `pop_back`, `clear`, `swap`, and move with equal
  or propagating allocators when copying `Hash` and `KeyEqual` does not throw. `erase(key)` can
  throw only from hashing its argument, before any change.
- **Basic**: range `insert` (elements inserted before the failure stay, in place).
- If assigning `Hash` or `KeyEqual` throws during copy or move assignment, the destination is left
  empty.
- `Hash` and `KeyEqual` must not throw during erase or rehash; rehashing uses the stored hashes.
- `swap` requires that swapping `Hash` and `KeyEqual` does not throw.
- `rekey` requires a `Key` with a non-throwing move constructor.
