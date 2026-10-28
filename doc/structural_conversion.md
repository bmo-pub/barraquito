# Codecs: custom and structural representations

`#include <bq/tree.hpp>`. `<bq/codec.hpp>` declares `bq::type_tag` and the conversion errors.
`<bq/doc.hpp>` includes the built-in codecs.

A **Codec** maps a value type to a Tree representation using the Tree's **Payload**, its
**Descendants**, or both. `t.as<T>(…)` decodes and `t.put(…)` encodes through one Codec
customization pair that receives the whole Tree. Payload-only and structural describe
representations, not different mechanisms. The read policies, Path Resolution and built-in
codecs are described in [Payload conversion](payload_conversion.md).

## Codec contract

Tree calls these functions by dependent, unqualified argument-dependent lookup (ADL):

```cpp
decode_tree(source, bq::type_tag<Request>{})   // -> std::expected<Result, bq::conversion_failure>
encode_tree(target, value)                     // -> std::expected<void, bq::conversion_failure>
```

- `source` is the selected Tree with the receiver's constness and value category, also after
  Path Resolution. `Result` need not be `Request`; use `std::reference_wrapper<U>` for
  reference results. Tree implements every read policy around the result.
- `target` is the selected Tree as a mutable lvalue reference, even on an rvalue receiver.
  `value` is forwarded with its value category. The return type must be exactly
  `std::expected<void, bq::conversion_failure>`.
- Read and write support are independently optional. A conversion is available only when the
  call is well formed and returns the required type; constrain unsupported operations out.
  There is no unconstrained fallback and no second customization family or precedence rule.
- The mechanism works for every `bq::tree`. Each Codec constrains the Trees it supports, for
  example by Payload type, by Children capabilities, or to Documents only.
- Return expected failures. Allocation failures and other exceptions may propagate.

Each Codec's mutation scope, failure guarantee and borrow safety are its own responsibility.

Built-ins are grouped by value family under `<bq/codec/>`: `scalar.hpp` for numeric and bool
text, `text.hpp` for character and string values, `binary.hpp` for `bin`, spans and Flexarrays,
and `tuple.hpp` for pairs and tuples. A value family's header does not imply a payload-only
or structural representation. Include the relevant headers explicitly for other Trees;
`<bq/doc.hpp>` includes all four. The byte codecs call the Tree hooks directly; there is no
separate byte-codec customization contract.
Future chrono or SIMD codecs can have their own opt-in value-family headers without choosing
between payload and descendant representations now.

## Built-in positional pairs and tuples

`std::pair<A, B>` and `std::tuple<T...>` use one ordered child Entry per element. For a
Document, each Entry has an empty key; for a sequence-Children Tree, Entries have no keys.
The parent Payload is empty. A two-element tuple and a pair have the same representation:
the requested type selects the result. `std::tuple<>` is an empty Tree.

Decoding requires exactly the requested number of Entries, an empty parent Payload, and
empty keys in keyed Children. A wrong count, non-empty key or non-empty Payload returns
`invalid_structure`; a nested codec failure retains its own reason. Each element uses its
own Codec, so pairs and tuples can nest and contain application-defined types. Reference
element types such as `std::tuple<T&>` are not supported. Borrowing value elements such as
`std::string_view` obey the nested codec's source-lifetime constraints, including rejection
of an rvalue Tree when the result would borrow from it.

An lvalue pair or tuple forwards each element as a mutable lvalue, so element codecs that
take `value&` compose; a const pair or tuple requires element codecs that accept const
values.

Encoding replaces the parent Payload and all Children. It stages a new Tree with the
destination allocator and swaps only on success, leaving the target unchanged on a returned
failure or an exception. A moved input may have moved-from elements after failure. A
`put(path, value)` may still leave Entries created by Path Resolution. The codec is available
for Trees whose default-constructed Payload is empty and exposes `empty()`, with suitable
Children, nested element codecs, an allocator-aware detached Tree and a non-throwing swap.
Children must be a sized forward range that appends Entries at the end of iteration order.
This excludes containers such as `std::unordered_multimap`, whose iteration order is not
a positional contract. A keyed container must permit repeated empty keys when the tuple has
two or more elements. Unsupported Trees are constrained out.

```cpp
#include <bq/doc.hpp>
#include <cassert>
#include <string>
#include <tuple>
#include <utility>

int main() {
    bq::doc document;
    document.put(std::pair{42, std::string("hello")});
    auto [number, text] = document.as<std::tuple<int, std::string>>();
    assert(number == 42 && text == "hello");
}
```

### Where to declare a Codec

ADL searches the namespaces associated with the Tree and with the value or request type:

- `bq`, through the Tree and through `bq::type_tag`;
- for `bq::tree<Payload, Children>`, the Payload's namespace and its template arguments'
  namespaces. The key, hash and comparator of `bq::assoc_tree` and `bq::doc` are not
  associated, because they reach the Tree only through a member template of a `bq::detail`
  class;
- for decoding, the request type's namespace and its template arguments' namespaces;
  for encoding, the value type's namespace and its template arguments' namespaces.

Put a Codec for an application type in that type's namespace. Put a Codec for a
standard-library or other external type either in that type's namespace if you own it, or in
`bq`. Never add declarations to `std`. A namespace next to the call site is not searched unless
it is associated. Declarations must precede the first instantiation that checks or uses the
conversion. Prefer explicit return types: deduced return types make constraint checks
instantiate codec bodies.

### Borrowing and value category

A borrowing decoder must reject rvalue Trees and preserve source constness in its constraints;
a `Tree const&` overload alone also accepts rvalues. Owning decoders can forward an rvalue
source to move content out. Nested reads inside a Codec keep these rules when they forward
the source: `std::forward<Tree>(source).template as<U>(path)`.

```cpp
#include <bq/tree.hpp>
#include <cassert>
#include <concepts>
#include <expected>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace app {
struct payload { std::string text; };
struct text_view { std::string_view text; };

template <class Tree>
concept text_tree = std::same_as<typename std::remove_cvref_t<Tree>::payload_type, payload>;

template <text_tree Tree>
    requires std::is_lvalue_reference_v<Tree&&>
auto decode_tree(Tree&& source, bq::type_tag<text_view>)
    -> std::expected<text_view, bq::conversion_failure> {
    return text_view{source.payload().text};
}

template <text_tree Tree>
auto decode_tree(Tree&& source, bq::type_tag<std::string>)
    -> std::expected<std::string, bq::conversion_failure> {
    return std::forward_like<Tree>(source.payload().text);
}

template <text_tree Tree>
auto encode_tree(Tree& target, std::string_view value)
    -> std::expected<void, bq::conversion_failure> {
    std::string replacement(value);
    target.payload().text.swap(replacement);
    return {};
}
}

int main() {
    bq::tree<app::payload> t;
    t.put(std::string_view{"hello"});
    assert(std::as_const(t).as<app::text_view>().text == "hello");
    auto owned = std::move(t).as<std::string>();     // Moves the text out.
    assert(owned == "hello");
    // std::move(t).as<app::text_view>() is constrained out.
}
```

## Decoding structural representations

A decoder reads the Payload and Descendants with ordinary `as` and `find` calls, which keep the
read policies and Resolution rules. It may construct a result that has no default constructor.
Nested failure handling belongs to the Codec author. Choose one approach per field:

- **Propagate** another Codec's result: call `decode_tree(child, bq::type_tag<U>{})` and
  return its `std::unexpected` error.
- **Discard details** with an optional or fallback read.
- **Translate** exceptions from required reads into a returned failure.

Two reasons describe structural failures: `missing_field` for an absent required field, and
`invalid_structure` for a representation whose structure is invalid, such as conflicting
alternatives. Required reads report them as `bq::conversion_error`; optional and fallback reads
handle them like any returned failure. The pointer policy remains limited to reference results.

```cpp
#include <bq/doc.hpp>
#include <cassert>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace app {
using namespace std::string_view_literals;

inline auto failure(bq::conversion_reason reason) {
    return std::unexpected(bq::conversion_failure{reason});
}

template <class T, class Path>
auto field_or(bq::doc const& source, Path const& path, T fallback)
    -> std::expected<T, bq::conversion_failure> {
    auto const* field = source.find(path);
    if (!field) {
        return fallback;                              // Default only when absent.
    }
    return decode_tree(*field, bq::type_tag<T>{});    // Propagate invalid content.
}

struct vec3 { int x = 0, y = 0, z = 0; };

auto decode_tree(bq::doc const& source, bq::type_tag<vec3>)
    -> std::expected<vec3, bq::conversion_failure> {
    auto const x = field_or(source, bq::any("x"sv), 0);
    auto const y = field_or(source, bq::any("y"sv), 0);
    auto const z = field_or(source, bq::any("z"sv), 0);
    if (!x || !y || !z) {
        return std::unexpected(!x ? x.error() : !y ? y.error() : z.error());
    }
    return vec3{*x, *y, *z};
}

struct quaternion { int w, x, y, z; };

auto decode_tree(bq::doc const& source, bq::type_tag<quaternion>)
    -> std::expected<quaternion, bq::conversion_failure> {
    try {
        return quaternion{source.as<int>(bq::single("w"sv)), source.as<int>(bq::single("x"sv)),
                          source.as<int>(bq::single("y"sv)), source.as<int>(bq::single("z"sv))};
    } catch (bq::resolution_error const& error) {
        return failure(error.reason() == bq::resolution_errc::missing
                           ? bq::conversion_reason::missing_field
                           : bq::conversion_reason::invalid_structure);
    } catch (bq::conversion_error const& error) {
        return failure(error.reason());
    }
}

struct rotation { std::variant<vec3, quaternion> value; };

auto decode_tree(bq::doc const& source, bq::type_tag<rotation>)
    -> std::expected<rotation, bq::conversion_failure> {
    auto const* euler = source.find(bq::any("euler"sv));
    auto const* turn = source.find(bq::any("quaternion"sv));
    if (euler && turn) {
        return failure(bq::conversion_reason::invalid_structure);
    }
    if (turn) {
        return decode_tree(*turn, bq::type_tag<quaternion>{}).transform([](quaternion q) {
            return rotation{q};
        });
    }
    if (euler) {
        return decode_tree(*euler, bq::type_tag<vec3>{}).transform([](vec3 v) {
            return rotation{v};
        });
    }
    return rotation{};
}

struct endpoint {
    endpoint(std::string host, int port) : host(std::move(host)), port(port) {}
    std::string host;
    int port;
};

auto decode_tree(bq::doc const& source, bq::type_tag<endpoint>)
    -> std::expected<endpoint, bq::conversion_failure> {
    auto host = source.as<std::string>(std::nullopt);
    if (!host || host->empty()) {
        return failure(bq::conversion_reason::missing_field);
    }
    return endpoint(*std::move(host), source.as<int>(bq::any("port"sv), 80));  // Absorbs all.
}
}

int main() {
    using namespace std::string_view_literals;
    auto const config = bq::make_doc({
        {"server", {{bq::self, "example.org"}, {"port", "http"}}},
        {"offset", {{"y", 2}}},
        {"rotation", {{"euler", {}}, {"quaternion", {}}}},
    });
    assert(config.as<app::endpoint>(bq::any("server"sv)).port == 80);
    assert(config.as<app::vec3>(bq::any("offset"sv)).y == 2);
    assert(!config.as<app::rotation>(bq::any("rotation"sv), std::nullopt));
    try {
        (void)config.as<app::rotation>(bq::any("rotation"sv));
        assert(false);
    } catch (bq::conversion_error const& error) {
        assert(error.reason() == bq::conversion_reason::invalid_structure);
    }

    app::vec3 const spare{1, 1, 1};
    assert(config.as<app::vec3>(bq::any("missing"sv), spare).x == 1);   // Decoder not called.
    auto const* found = config.find(bq::any("missing"sv));
    assert((found ? *found : bq::doc()).as<app::vec3>().x == 0);         // Field defaults.
}
```

### Defaults and missing sources

- `field_or` above applies a default only when the field is absent; an invalid field still
  fails. A fallback read such as `source.as<int>(path, 80)` also absorbs invalid content and
  ambiguous Resolution. Choose the policy that matches the representation.
- Failed Path Resolution applies the caller's policy without invoking a decoder. A missing
  source is not replaced by an empty Tree. To apply a Codec's field defaults to an absent
  Sub-document, decode an empty Tree explicitly, as at the end of the example.
- An exception that a Codec does not catch escapes outer optional and fallback reads too.
  They handle returned failures and ordinary Resolution failures only. No nested-read helper
  or automatic error context is provided.

## Encoding structural representations

The encoder receives the live target. It decides whether to change the Payload, the Children
or both, using ordinary `put`, `t[p]`, `erase` and `children()` calls, and can delegate nested
values to other codecs through `put` or by calling `encode_tree` to propagate their result.
Tree does not stage, copy, clear or replace the target, and does not change its owning Entry
Key.

- **Update.** Write the content that belongs to the representation and keep the rest. The
  built-in scalar codecs work this way: they replace the Payload and keep the Children.
- **Replacement.** Remove obsolete content as well. For example, writing a duration of only
  minutes must remove an earlier `hours` Entry.
- **Partial failure.** A returned failure or an exception may leave earlier changes in place.
  Tree promises no rollback; the Codec states its own guarantee.
- **Path writes.** `t.put(path, value)` first resolves `path` with creating Resolution, then
  encodes. Entries created by Resolution remain if encoding fails, even when the Codec
  itself replaces its target atomically.

This Codec for an external type is declared in `bq`, which `bq::doc` associates:

```cpp
#include <bq/doc.hpp>
#include <cassert>
#include <chrono>
#include <expected>
#include <string_view>
#include <utility>

namespace bq {
template <class Rep, class Period>
auto encode_tree(doc& target, std::chrono::duration<Rep, Period> value)
    -> std::expected<void, conversion_failure> {
    using namespace std::chrono;
    using namespace std::string_view_literals;
    auto const total = duration_cast<seconds>(value);
    auto const h = duration_cast<hours>(total);
    auto const m = duration_cast<minutes>(total - h);
    auto const s = total - h - m;
    for (auto const& [key, count] :
         {std::pair{"hours"sv, h.count()}, {"minutes"sv, m.count()}, {"seconds"sv, s.count()}}) {
        if (count == 0) {
            target.erase(any(key));                  // Remove stale components.
        } else {
            target.put(single(key), count);
        }
    }
    return {};
}
}

int main() {
    using namespace std::chrono_literals;
    using namespace std::string_view_literals;
    auto t = bq::make_doc({{"note", "kept"}});
    t.put(1h + 5min);
    t.put(5min);
    assert(!t.find(bq::any("hours"sv)));
    assert(t.as<int>(bq::any("minutes"sv)) == 5);
    assert(t.find(bq::any("note"sv)));
}
```

### Codec-owned atomic replacement

A Codec that promises to leave its target unchanged on failure prepares a detached Tree and
commits it with an operation that cannot fail. The example below states its preconditions:

- The detached Tree is built with `target.get_allocator()`, so every written Payload, Key and
  nested Entry uses the destination allocator, including a PMR memory resource.
- The commit is `swap`, which does not throw for Documents and requires equal allocators. The
  target's Payload must also use the Tree's allocator, as Trees built through Tree and Document
  operations from one allocator do. Other Trees need their own commit argument.
- Path creation before encoding is not rolled back.

```cpp
#include <bq/doc.hpp>
#include <cassert>
#include <concepts>
#include <expected>
#include <memory_resource>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace app {
struct settings { std::vector<std::pair<std::string, int>> entries; };

template <class Tree>
    requires std::same_as<Tree, bq::doc> || std::same_as<Tree, bq::pmr::assoc_tree<
        std::pmr::string, bq::pmr::flexarray<std::byte>, bq::doc::children_type::hasher,
        bq::doc::children_type::key_equal>>
auto encode_tree(Tree& target, settings const& value)
    -> std::expected<void, bq::conversion_failure> {
    static_assert(std::is_nothrow_swappable_v<Tree>);
    Tree staged(target.get_allocator());
    for (auto const& [key, number] : value.entries) {
        if (number < 0) {
            return std::unexpected(bq::conversion_failure{bq::conversion_reason::out_of_range});
        }
        staged.put(bq::append(std::string_view(key)), number);
    }
    swap(target, staged);
    return {};
}
}

int main() {
    auto t = bq::make_doc({{"stale", 1}});
    auto const before = t;
    try {
        t.put(app::settings{{{"a", 1}, {"b", -1}}});
    } catch (bq::conversion_error const&) {
    }
    assert(t == before);
    t.put(app::settings{{{"a", 1}}});
    assert(!t.find(bq::any("stale")) && t.as<int>(bq::any("a")) == 1);
}
```

## Migrating from Payload codecs

The former hooks `decode_payload(payload, bq::type_tag<T>)`, `encode_payload(payload, value,
bq::encode_tag)` and `encode_payload(payload, value)` are no longer called, and
`bq::encode_tag` is removed. To migrate a Payload codec:

1. Rename it to `decode_tree` or `encode_tree` and take the Tree instead of the Payload:
   `Tree&&` (or `Tree const&` for owning reads) for decoders and `Tree&` for encoders.
2. Constrain the Tree, for example by `payload_type`, and use `source.payload()` or
   `target.payload()` where the codec used the Payload. A Payload-only encoder that touches
   nothing else keeps preserving the Children.
3. Keep the borrow constraints on the Tree's value category and constness rather than on the
   Payload's.
4. Merge a tagged and an untagged encoder into one `encode_tree`. A codec for a
   standard-library Payload or value can stay in `bq`, which the Tree associates.
