# `bq::compact_vector`

`#include <bq/compact_vector.hpp>`

A resizable contiguous sequence whose object holds only a begin and an end pointer. The capacity
is stored at the start of the heap block. An empty vector holds no allocation.

```cpp
bq::compact_vector<int> values;   // two null pointers, no allocation
values.push_back(1);              // one block: capacity header, then the elements
values.reserve(16);
values.clear();
values.shrink_to_fit();           // frees the block
```

## Types

- `bq::compact_vector<T, Allocator = std::allocator<T>, Options = void>`

It exposes `value_type`, `allocator_type`, `size_type`, `difference_type`, `reference`,
`const_reference`, `pointer`, `const_pointer`, `iterator`, `const_iterator`, `reverse_iterator`
and `const_reverse_iterator`. `iterator` is `T*` and `const_iterator` is `T const*`. They are
contiguous iterators.

`T` can be incomplete where the vector is declared, as for `std::vector`. It must be complete
before any member is used:

```cpp
struct node {
    int value;
    bq::compact_vector<node> children;
};
```

## Interface

The interface is the C++23 `std::vector` interface, with the same semantics and exception
guarantees: the constructors (including `std::from_range`, copy and move), copy and move
assignment, `assign`, `assign_range`, element
access, iterators, `reserve`, `shrink_to_fit`, every `insert` overload, `insert_range`,
`emplace`, `erase`, `push_back`, `emplace_back`, `append_range`, `pop_back`, `resize`, member and
non-member `swap`, `==`, `<=>`, and the deduction guides. There is no `bool` specialization: `bq::compact_vector<bool>`
is an ordinary vector of `bool`.

`erase(v, value)` and `erase_if(v, predicate)` are declared in namespace `bq`, and argument-dependent
lookup finds them. Call them unqualified, or as `bq::erase`. A program must not add overloads to
namespace `std`, so `std::erase(v, value)` does not compile.

## Allocators

Compact Vector follows the allocator-aware container requirements, as `std::vector` does:

- Copy construction gets its allocator from `select_on_container_copy_construction`.
- Copy assignment, move assignment, and `swap` follow `propagate_on_container_copy_assignment`,
  `propagate_on_container_move_assignment`, and `propagate_on_container_swap`.
- A move assignment between unequal allocators that do not propagate moves the elements one by
  one into the target's own block. A move construction with an unequal allocator does the same.
- Swapping two vectors whose allocators are unequal and do not propagate is undefined behavior.
- The move constructor is `noexcept`. Move assignment and `swap` are `noexcept` when the allocator
  propagates or is always equal.
- Elements are constructed through `std::allocator_traits::construct`. With
  `std::pmr::polymorphic_allocator`, elements that use allocators get the vector's memory
  resource:

```cpp
std::pmr::monotonic_buffer_resource resource;
bq::compact_vector<std::pmr::string, std::pmr::polymorphic_allocator<std::pmr::string>> names(
    &resource);
names.emplace_back("a long name that does not fit in the small string buffer");
// names.front().get_allocator().resource() == &resource
```

With `std::pmr::polymorphic_allocator`, the object takes three words.

Fancy pointers are not supported. The allocator's `pointer` type must be `T*`, and a
`static_assert` rejects other types.

## Layout

- The object holds a begin pointer, an end pointer, and the allocator. With an empty allocator,
  such as `std::allocator`, the object takes two words.
- An empty vector has two null pointers and holds no allocation. `capacity()` is then 0 and
  reads no memory.
- One heap block holds the capacity, then the elements. The capacity header is padded so that
  the first element is aligned for `T`. The block is allocated through the allocator, rebound to a
  storage unit type that is aligned for both the header and `T`.
- `max_size()` allows for the header.
- With the default options, one-by-one appends grow the capacity by half: 1, 2, 3, 4, 6, 9,
  13, … See [Options](#options).

## Options

The third template parameter selects the options. `void`, the default, means the default
options. Build other options with `bq::compact_vector_options_t<…>` from Boost.Container's
option setters:

```cpp
#include <boost/container/options.hpp>

using doubling = bq::compact_vector_options_t<
    boost::container::growth_factor<boost::container::growth_factor_100>>;

bq::compact_vector<int, std::allocator<int>, doubling> values;   // capacities 1, 2, 4, 8, …
```

- `boost::container::growth_factor<P>` sets the growth policy. `P` is any function object with
  Boost's documented signature
  `template <class SizeType> SizeType operator()(SizeType cur_cap, SizeType add_min_cap, SizeType max_cap) const`.
  Boost provides `growth_factor_50`, `growth_factor_60`, and `growth_factor_100`. The default is
  `growth_factor_50`. Compact Vector is optimized for size, so the default grows more slowly than
  most `std::vector` implementations.
- `boost::container::stored_size<…>` is rejected with a `static_assert`. The object stores no
  counts, so it could only shrink the heap header, and alignment usually cancels even that.
- No other Boost.Container option is supported.

With the defaulted `Options`, `bq::compact_vector` matches both a `template <class, class> class`
and a `template <class> class` template template parameter.

## When to prefer it over `std::vector`

Use it for containers that usually stay empty or small and that occur in large numbers, such as
the Children of every leaf Tree. It saves at least one word per object, and an empty vector costs
nothing on the heap. Reading `capacity()` reads the heap block, and every block has a small header.
When the vectors are few or large, use `std::vector`.

## As Tree Children

Pass it directly as the Children template of a Tree:

```cpp
bq::tree<int, bq::compact_vector> numbers{1, {bq::tree<int, bq::compact_vector>{2}}};
numbers.children().emplace_back(3);
```

The child Tree is incomplete where the Children are declared, which Compact Vector accepts. Every
Tree is at least one word smaller than with `std::vector` Children, and a leaf Tree holds no
allocation for its Children. Use `bq::compact_vector<T, std::pmr::polymorphic_allocator<T>>`
through an alias for a `std::pmr` Tree. Compact Vector Children cannot be used in constant
evaluation.

## Differences from `std::vector`

- **Not constexpr.** Reading the capacity header needs a reinterpretation that constant
  evaluation does not allow. No member is constexpr, so a Compact Vector cannot be used in
  constant evaluation.
- **`erase` and `erase_if` are in namespace `bq`.** Argument-dependent lookup finds them, but
  `std::erase(v, value)` does not compile.
