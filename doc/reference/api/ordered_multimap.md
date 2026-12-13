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

Template parameters:

```cpp
template <class Key, class Mapped, class Hash = std::hash<Key>,
          class KeyEqual = std::equal_to<Key>,
          class Allocator = std::allocator<std::pair<const Key, Mapped>>,
          template <class, class> class OrderContainer = bq::compact_vector,
          std::size_t IndexThreshold = 16>
```

`OrderContainer` holds the sequence order (see [Order container](#order-container)).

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
  `contains`, `erase(key)` returning the number erased, `rekey(pos, key)`,
  `has_duplicate_keys()` (whether two elements have equal keys; see the index section for its
  cost; always `false` for `ordered_map`). With transparent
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

## Order container

The container keeps its sequence order in `OrderContainer<slot, A>`. Here, `slot` is an internal
pointer to an element node, and `A` is `Allocator` rebound to `slot`. The container uses this
allocator for everything it allocates, rebound for nodes, the index, keys and values. Growth,
`reserve`, `capacity`, `shrink_to_fit` and `max_size` come from the order container. Elements stay
in their nodes; the order container only holds pointers to them.

The default is `bq::compact_vector` (see [`bq::compact_vector`](compact_vector.md)). `std::vector` and
`boost::container::vector` also work directly:

```cpp
template <class Key, class Mapped>
using vector_ordered_multimap =
    bq::ordered_multimap<Key, Mapped, std::hash<Key>, std::equal_to<Key>,
                         std::allocator<std::pair<Key const, Mapped>>, std::vector>;

template <class Key, class Mapped>
using boost_ordered_multimap =
    bq::ordered_multimap<Key, Mapped, std::hash<Key>, std::equal_to<Key>,
                         std::allocator<std::pair<Key const, Mapped>>, boost::container::vector>;
```

To configure an order container, give it a two-parameter alias. For example, `bq::compact_vector`
that doubles its capacity:

```cpp
template <class T, class Allocator>
using doubling_vector = bq::compact_vector<
    T, Allocator,
    bq::compact_vector_options_t<
        boost::container::growth_factor<boost::container::growth_factor_100>>>;

bq::ordered_multimap<std::string, int, std::hash<std::string>, std::equal_to<std::string>,
                     std::allocator<std::pair<std::string const, int>>, doubling_vector>
    doubling;
```

An order container with inline storage avoids the allocation for small containers. For example,
`boost::container::small_vector` that holds up to 8 slots inline:

```cpp
template <class T, class Allocator>
using small_order = boost::container::small_vector<T, 8, Allocator>;

bq::ordered_multimap<std::string, int, std::hash<std::string>, std::equal_to<std::string>,
                     std::allocator<std::pair<std::string const, int>>, small_order>
    small;
```

With such an order container, swap and move keep positional iterators valid only when the order
container's own iterators stay valid. For `small_vector`, that is only when the slots are on the
heap. References and lookup are not affected (see [Stability](#stability)).

`OrderContainer<slot, A>` must satisfy the `bq::order_container` concept, declared in
`<bq/ordered_multimap.hpp>`. A container that does not satisfy it gives a `static_assert` error.
The concept checks for:

- `allocator_type`, `value_type`, construction from an allocator, and `get_allocator`;
- a `noexcept` move constructor, and member `swap`;
- `data` (returning `value_type*`), `size`, `max_size`, `empty`, `capacity`, `reserve`,
  `shrink_to_fit` and `clear`;
- `begin` and `end` returning contiguous iterators;
- `insert(const_iterator, value_type)` and `erase(const_iterator, const_iterator)`.

The order container must also meet these requirements, which the concept cannot check:

- After `reserve(n)`, no insert reallocates until the size exceeds `n`.
- `insert` gives the strong exception guarantee.
- `erase`, `clear` and `swap` do not throw.
- After a move construction, the source is empty.

The container never copies the order container, and never moves it between unequal allocators.
It copies and moves the elements itself.

## Recursive types

`Mapped` may be incomplete where the container is declared, so it can hold its own type and serve
as `bq::tree` children:

```cpp
struct node { bq::ordered_multimap<std::string, node> children; };
```

For a `bq::tree` with `ordered_multimap` children, use `bq::assoc_tree` (see [`bq::doc`](doc.md)).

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
  all iterators valid; the iterators then refer to the other container. With an order container
  that has inline storage, this applies only when the order container's own iterators survive the
  swap or move. Otherwise swap and move invalidate all positional iterators of the containers.

A move with an unequal allocator that does not propagate (an allocator-extended move, or move
assignment) moves each element into a new node instead: iterators and references into the source
are invalidated, and the source is left valid but unspecified.

Key iterators are a lookup result, not a position: a range returned by `equal_range` is valid only
until the container is next modified, moved or swapped. To keep an element across such a change,
keep a reference to it. Or convert its key iterator to a positional iterator first; the
positional iterator then follows the rules above.

## Lookup cost and the index

Each element stores the hash of its key. Without a hash index, lookup is a linear scan that
compares hashes first. Above `IndexThreshold` elements, a hash index (Boost.Intrusive) is built
once the stored hashes are not all equal: an index with one bucket makes no lookup faster. So a
container whose keys all have the same hash (for example the Entries of a `bq::doc` sequence,
whose Keys are all `""`) never builds one, however large it grows.

- The insert that takes the size past the threshold checks all stored hashes and builds the
  index if they differ.
- Above the threshold without an index, all stored hashes are equal, so each insert compares its
  hash with that of one other element and builds the index if they differ.
- A copy builds the index if it is above the threshold and its hashes differ.
- `rekey` above the threshold without an index builds the index first if the new hash differs
  from that of another element.

Lookups never build the index, allocate or throw `bad_alloc`. Once built, the index is kept until
`clear()`, also when erasing brings the size back down. Which duplicate `find` returns may change
when the index is built; the order within `equal_range` is
unspecified. `find_nth(key, n)` always counts in sequence order. When the hash index exists,
`n == 0` and `n == -1` visit only the elements with `key`. Other values of `n`, and all values
without the hash index, scan the sequence: forward for `n >= 0`, backward for `n < 0`. It
allocates nothing.

`has_duplicate_keys()` compares stored hashes before keys and hashes no key again. With the hash
index it compares each element only with the later elements in its bucket; without it, with the
later elements in the sequence (quadratic, but only up to `IndexThreshold` elements unless all
hashes are equal). It stores nothing, adds no work to inserts, and allocates nothing.

## Memory

A container is its order container plus one pointer for the index, with empty functors. With the
default `bq::compact_vector`, that is three pointers: 24 bytes on 64-bit with `std::allocator`, and
32 with `std::pmr::polymorphic_allocator`. `std::vector` adds one word. An order container with
inline storage adds its inline slots. An empty container allocates nothing if its order container
allocates nothing when empty.

Each element is one allocation (the pair plus three words). The order container holds one slot
pointer per element and grows by its own policy (1.5× for the default). The index adds a bucket
array (one word per bucket, load factor at most 1) once built. It is not built while all stored
hashes are equal (see Lookup cost and the index).

## Allocators

Allocator-aware like the standard containers: allocator-extended copy and move constructors,
`propagate_on_container_*`, and keys and values constructed with uses-allocator construction, so
`std::pmr` arenas reach every key and value. As with standard containers, a plain copy of a pmr
container uses the default resource. Allocators with fancy pointers are not supported.

Swapping containers whose allocators compare unequal and do not propagate on swap is undefined
behaviour, as for standard containers.

## Destructor skip in a monotonic arena

In a `std::pmr::monotonic_buffer_resource`, the destructor does not destroy the elements, because
the arena ignores every `deallocate` call. The container's own order array still
deallocates normally. The destructor skips the walk when both checks pass:

1. **Static check**: `bq::pmr::releasable<Key>` is true, the Mapped type is releasable, the order
   container is releasable, and the allocator is a `std::pmr::polymorphic_allocator<T>` or a
   `bq::pmr::aligned_allocator<T, N>`. If the Mapped type is a `bq::tree` whose children container
   is this container, only its Payload is checked.
2. **Run-time check**, only for a non-empty container: the dynamic type of the allocator's
   resource is exactly `std::pmr::monotonic_buffer_resource`. A derived resource can override
   `do_deallocate`, so it keeps the walk.

This applies to every `pmr` container, not only to `bq::pmr::doc`. A container with
`std::allocator` (for example in `bq::doc`) always destroys its elements. `std::string` Keys under
a `pmr` allocator allocate from the heap, so they keep the walk.

### `bq::pmr::releasable`

```cpp
namespace bq::pmr {
template <class T>
inline constexpr bool releasable = std::is_trivially_destructible_v<T>;
}
```

`releasable<T>` is `true` when destroying a `T` only returns memory to its `pmr`-family allocator
and has no other effect. The library sets it for:

- `std::basic_string<C, Traits, A>` with a `pmr`-family `A` (so `std::pmr::string`).
- `std::vector<T, A>`, `bq::flexarray<T, Tag, A>` and `bq::compact_vector<T, A, Options>` with a
  `pmr`-family `A` and a trivially destructible `T`.
- `bq::ordered_multimap` and `bq::ordered_map` when the static check above passes and the hash and
  key-equality types are releasable.
- `bq::tree<Payload, Children>` when the Payload and the children container are releasable.

You can specialize it for your own types:

```cpp
template <>
inline constexpr bool bq::pmr::releasable<my_payload> = true;
```

**Warning**: if you set `releasable<T>` to `true` for a type whose destructor does more than
return memory to the arena, that destructor does not run in a monotonic arena. Its resources leak
and its side effects are lost.

## Exception guarantees

- **Strong**: single-element `emplace`, `insert`, `emplace_back`, `push_back`, `try_emplace`;
  `rekey`, also when it builds the index (on failure the key is unchanged and no index exists); an
  insert that builds the index (on failure the element is not inserted and no index exists); copy
  assignment, except as below.
- **Never throws**: `erase` by position or range, `pop_back`, `clear`, `swap`, and move with equal
  or propagating allocators when copying `Hash` and `KeyEqual` does not throw. `erase(key)` can
  throw only from hashing its argument, before any change.
- **Basic**: range `insert` (elements inserted before the failure stay, in place).
- If assigning `Hash` or `KeyEqual` throws during copy or move assignment, the destination is left
  empty.
- `Hash` and `KeyEqual` must not throw during erase or rehash; rehashing uses the stored hashes.
- `swap` requires that swapping `Hash` and `KeyEqual` does not throw.
- `rekey` requires a `Key` with a non-throwing move constructor.
