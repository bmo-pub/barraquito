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
defaults (`std::vector`, `std::list`, `std::forward_list`) can be passed directly; anything else
needs an alias such as `dict` above.

Resolve, create and erase a **Descendant** at a **Path** with `at`, `find`, `[]` and `erase`
(see `path.md`):

```cpp
config.at(bq::any("server") / bq::any("port")).payload();   // throws bq::resolution_error on a miss
config[bq::any("server") / bq::any("host")].payload() = "localhost";   // creates on a miss
config.erase(bq::any("server") / bq::any("port"));
```

Read or replace a Payload with `as<T>()` and `put()`, at the root or at a Path.
See [Payload conversion](payload_conversion.md) for read policies, built-in binary/text
codecs, ownership and custom codecs.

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
| `t(p, value)` | `t.put(p, value)`: encode the Payload; Children are kept |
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

## Which containers work

| Children | Works |
|---|---|
| `std::vector`, `std::list`, `std::forward_list` | yes (guaranteed) |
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
- **Depth is limited by the stack.** Destruction, copy and `==` recurse once per level. Code that
  builds trees from untrusted input must limit depth.
- **No ordering.** Trees support `==` and `!=` only.
- **No parent links.** A tree knows neither its parent nor its own key or index.
