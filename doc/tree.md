# `bq::tree` and `bq::boxed`

`#include <bq/tree.hpp>`, `#include <bq/boxed.hpp>`

A **Tree** is a container adaptor: every node carries one **Payload** and a container of child
trees (its **Children**). The container is chosen by the user and exposed as-is.

```cpp
bq::tree<int> numbers{1, {bq::tree<int>{2}, bq::tree<int>{3}}};   // std::vector children
numbers.children().emplace_back(4);

template <class T> using dict = std::unordered_map<std::string, T>;
bq::tree<std::string, dict> config("root");
config.children()["server"].children().try_emplace("port", "8080");
```

`Children` is any template taking the child type. Templates whose remaining parameters have
defaults (`std::vector`, `std::list`, `std::forward_list`) can be passed directly; anything else
needs an alias such as `dict` above.

## Which containers work

| Children | Inline | Through `bq::boxed` |
|---|---|---|
| `std::vector`, `std::list`, `std::forward_list` | yes (guaranteed) | yes |
| `std::map`, `std::set`, unordered containers | yes (works on libstdc++, libc++) | yes |
| Boost.Container (`vector`, `deque`, `map`, `flat_map`, …) | yes (documented by Boost) | yes |
| `bq::ordered_multimap`, `bq::ordered_map` (see `ordered_multimap.md`) | yes (guaranteed) | yes |
| `std::deque` | **no** on libc++ | yes |
| Boost.MultiIndex, `std::array`, `small_vector`, `static_vector` | **no** | yes |

## Boxed children

`bq::boxed<Container, Allocator = std::allocator<void>>` keeps the children behind an owning
pointer created on first non-const access. A leaf costs one pointer instead of a whole empty
container, and containers that cannot hold an incomplete type become usable.

```cpp
template <class T> using kids = bq::boxed<std::vector<T>>;
bq::tree<int, kids> root(1);
root.children()->emplace_back(2);       // allocates the container now
std::as_const(root).children()->size(); // never allocates; an unallocated box reads as empty
```

With a stateful allocator, name it explicitly as the second argument; it cannot be read from
`Container` because the tree is still incomplete at that point:

```cpp
template <class T>
using pmr_kids = bq::boxed<std::pmr::vector<T>, std::pmr::polymorphic_allocator<>>;
```

For fixed-size containers (`std::array`) an unallocated box reads as a default-constructed
container, so the implied tree is infinite; only walk the parts you have created.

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

- **Moves follow the container.** The move constructor is `noexcept` exactly when the
  container's is. Only `std::vector` (and `bq::boxed`) guarantee it; with other children, a growing
  `std::vector<tree>` may copy whole subtrees instead of moving them. The test suite warns per
  toolchain (`--log_level=warning`). Measured:

  | Children | libstdc++ | libc++ | MSVC |
  |---|---|---|---|
  | `std::vector`, `std::forward_list` | nothrow | nothrow | nothrow |
  | `std::list`, `std::map`, `std::unordered_map` | nothrow | nothrow | **may throw** |
  | `bq::boxed<…>` | nothrow | nothrow | nothrow |
- **Depth is limited by the stack.** Destruction, copy and `==` recurse once per level. Code that
  builds trees from untrusted input must limit depth.
- **No ordering.** Trees support `==` and `!=` only.
- **No parent links.** A tree knows neither its parent nor its own key or index.
