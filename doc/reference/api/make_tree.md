# Tree composition: `t(p, …)`, `bq::make_tree` and `bq::make_doc`

`#include <bq/tree.hpp>` for the call operator, `#include <bq/make_tree.hpp>` for `bq::make_tree`, `#include <bq/doc.hpp>` for `bq::make_doc` and `bq::pmr::make_doc`.

## Call operator: compose a Tree inline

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
| `t(p, value)` | `t.put(p, value)`: encode through the value's Codec; scalar codecs keep Children |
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

## Tree initializer: build a Tree from a description


A **Tree initializer** builds a Tree from nested braces. Each operation forwards to the
call operator above. Encoding, replacement, optional sources, Resolution and failures are
the same as in a chain.

```cpp
auto d = bq::make_doc({
    {"server", {
        {"host", "localhost"},
        {"port", 8080}
    }},
    {"server", {
        {"host", "backup"},
        {"port", 8081}
    }},
    {"items"_loc, {
        {bq::append(), "first"}
    }},
    {"defaults"_loc, other_doc},
    {bq::self, ""}
});

auto t = bq::make_tree<Tree>({...});              // Tree must be default-constructible
auto p = bq::make_tree<Tree>(alloc, {...});       // Tree(alloc), then the operations
```

```text
description := operation...
operation   := {selector}
             | {selector, value}
             | {selector, { description }}
```

| Operation | Effect |
|---|---|
| `{s, value}` | `t(s, value)` |
| `{s, { ... }}` | resolve or create `t[s]` once, then apply the nested operations to it |
| `{s}`, `{s, {}}` | `t[s]`: resolve or create, write nothing |

- Operations apply in source order. `make_doc` is `make_tree<bq::doc>`. For a `pmr` Document,
  `bq::pmr::make_doc(allocator, {...})` is `make_tree<bq::pmr::doc>(allocator, {...})` (see
  [`bq::doc`](doc.md)).
- A Path or Segment, including `bq::self`, is used as written. Any other first element is a
  **Key** and means `bq::append(key)`. Bare text is one Key, never Locator syntax: `"a/b"`
  appends one Entry with key `a/b`. `"a/b"_loc` navigates.
- A Key appends, so repeated `{"item", ...}` operations create separate Entries.
  Repeated `{"item"_loc, ...}` operations update one Entry. A later operation keeps the
  content that it does not mention. Unique-key Children reject a duplicate append with
  `bq::resolution_errc::exists`. Sequences take only a keyless `bq::append()`.
- A second element written as braces is always a nested description. To pass a value written
  as a brace list, name its type: `{"a", std::vector<int>{1, 2}}`. `{"a", {1, 2}}` does not
  compile.
- An operation that the call operator would reject does not compile. Examples: a Path that
  cannot be resolved for writing, a value without a codec, or a creating Path on a Tree
  without a default-initializable Payload.
- The description is used during the call only. Arguments, including borrowed keys, must stay
  valid until the call returns. Do not keep a description to apply it later.
- If an operation throws, the exception propagates unchanged and the partly built Tree is
  destroyed.

