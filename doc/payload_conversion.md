# Payload conversion: `as<T>()` and `put()`

`#include <bq/tree.hpp>` and `#include <bq/flexarray_codec.hpp>` for built-in codecs.
`<bq/codec.hpp>` declares the customization tags and conversion errors.

Convert one Tree's **Payload**, at the root or at a **Path**. Reads interpret the Payload
according to the requested type; writes replace it. Children and Entry keys are preserved.
The generic Tree API works with user-defined Payloads and codecs too.

The built-in codecs accept `bq::flexarray<std::byte, Tag, Allocator>`, including
`bq::pmr::flexarray<std::byte, Tag>`, for any tag and supported allocator. The bytes have no
runtime type, encoding or semantic tag. A read supplies the interpretation; a write erases
the source array's tag without changing the Payload's compile-time tag.

## Tree API

```cpp
#include <bq/tree.hpp>
#include <bq/flexarray_codec.hpp>
#include <cassert>
#include <optional>
#include <string>

int main() {
    bq::tree<bq::flexarray<std::byte>> t;
    t.put(42);                                     // Stores narrow text "42".
    assert(t.as<int>() == 42);
    assert(t.as<int>(std::nullopt).value() == 42);
    t.put("not a number");
    assert(t.as<int>(7) == 7);                      // Fallback on conversion failure.

    auto& child = t.put(bq::append(), 13);          // Creates and returns the child.
    assert(&child == &t.at(bq::nth(0)));
    assert(t.as<int>(bq::nth(0)) == 13);
    assert(!t.as<int>(bq::nth(1), std::nullopt));
    assert(t.as<int>(bq::nth(1), 7) == 7);
    assert(t.as<std::string>("fallback") == "not a number");
}
```

| Policy | Root | Path | Result on expected failure |
| --- | --- | --- | --- |
| Required | `t.as<T>()` | `t.as<T>(path)` | Throws |
| Optional | `t.as<T>(std::nullopt)` | `t.as<T>(path, std::nullopt)` | Empty optional |
| Pointer, reference-producing requests only | `t.as<T&>(nullptr)` | `t.as<T&>(path, nullptr)` | Null pointer |
| Fallback | `t.as<T>(fallback)` | `t.as<T>(path, fallback)` | Supplied fallback |

For a decoder returning `std::expected<R, bq::conversion_failure>`, required and fallback
reads return `R`. If `R` is `std::reference_wrapper<U>`, they unwrap it to `U&`, optional
reads return `std::optional<std::reference_wrapper<U>>`, and pointer reads return `U*`.
Other optional reads return `std::optional<R>`. A reference fallback must be a compatible
lvalue, never a temporary. A value fallback must be convertible to the result type.
`bq::bin<T>` requests return the underlying value/reference, not a wrapper.

Path reads resolve without creating Entries, with the same missing-selection and
duplicate-key ambiguity rules as [`at` and `find`](path.md). Use explicit Paths/Segments or
`bq::locator(...)`; bare strings are fallback values, not Paths. A missing Path differs from
an existing Tree with an empty Payload.

`t.put(value)` returns `t`; `t.put(path, value)` returns the selected descendant. Both
return `Tree&` for an lvalue receiver and `Tree&&` for an rvalue receiver. Writes require a
non-const receiver. Path writes resolve like [`t[p]`](path.md), creating missing Entries,
with its default-constructible Payload requirement (waived for an empty Path) and creating
Segments such as `append`. `t.put(bq::self, value)` writes the root Payload and returns `t`.

Decoders receive the selected Payload with the receiver's constness and value category,
also after path Resolution. Encoders always receive `Payload&`, even on an rvalue Tree;
the value argument is forwarded. A conversion is available only if that codec call is
supported. All read policies obey the same constraints.

## Errors

`bq::conversion_failure` holds a `reason` of type `bq::conversion_reason` and supports
equality. Codecs return it in `std::unexpected` for expected conversion failures:

| `conversion_reason` | Meaning |
| --- | --- |
| `incompatible_size` | Wrong scalar size, non-divisible element byte count or wrong span extent |
| `insufficient_alignment` | Storage address cannot support the requested borrow or transfer |
| `invalid_text` | Invalid syntax, empty numeric input or incomplete consumption |
| `out_of_range` | A syntactically complete number is outside the destination range |

Required reads and writes translate these failures to `bq::conversion_error`, derived
from `std::runtime_error`. Construct it from either a `conversion_reason` or a
`conversion_failure`; `reason()` returns the reason and `what()` names it. An unknown
enumerator value is retained by `reason()` and described as `unknown`.

Required path reads and writes retain distinct `bq::resolution_error`s for Resolution
failures. Optional, pointer and fallback path reads handle ordinary Resolution failures
as well as conversion failures. They do not suppress malformed Locator syntax, allocation
failures or unrelated exceptions from user code. Built-in array size/alignment failures
become conversion failures, rather than `bq::flexarray_cast_error`.

## Binary values and arrays

| Read request | Interpretation |
| --- | --- |
| `bq::bin<T>` | Copy one native binary representation into a `T` value |
| `bq::bin<T&>` or `T&` | Borrow one binary object |
| `std::span<T>` | Borrow binary elements |
| `std::span<T, N>` | Borrow exactly `N` binary elements |
| `bq::flexarray_view<T, Tag>` | Borrow elements with the requested semantic tag |
| `bq::flexarray_ref<T, Tag, A>` | Borrow the owner for typed access, mutation and extraction |
| `bq::flexarray<T, Tag, A>` | Copy an lvalue Payload; transfer a compatible non-const rvalue Payload |

`bq::bin<T>` is a wrapper with a `T value` member and deduction for `bq::bin(value)`.
`put(bq::bin(value))` copies one object's native representation. `put(span)`, `put(view)`
and `put(ref)` copy the referenced binary bytes. An owning array lvalue is copied; a
non-const owning array rvalue can transfer storage. Moving a borrowed handle still copies
bytes, not ownership. Requested tags supply a role without checking a stored role or values.

```cpp
#include <bq/tree.hpp>
#include <bq/flexarray_codec.hpp>
#include <cassert>
#include <span>
#include <utility>

int main() {
    bq::tree<bq::flexarray<std::byte>> t;
    t.put(bq::bin(42));
    assert(t.as<bq::bin<int>>() == 42);
    int& value = t.as<int&>();
    value = 43;
    assert(t.as<bq::bin<int&>>(nullptr) == &value);
    assert(std::as_const(t).as<int const&>() == 43);

    bq::flexarray<int> input(3, 7);
    t.put(input);
    auto elements = t.as<std::span<int, 3>>();
    assert(elements[2] == 7);
    auto copy = t.as<bq::flexarray<int>>();
    auto ref = t.as<bq::flexarray_ref<int>>();
    bq::tree<bq::flexarray<std::byte>> destination;
    destination.put(ref);                          // Copies; t still owns its bytes.
    auto extracted = ref.extract();                // Empties t's Payload.
    destination.put(std::move(extracted));         // Transfers the extracted allocation.
    assert(t.payload().empty());
    assert(copy.size() == 3);
}
```

Scalar reads require exactly `sizeof(T)` bytes. Array reads require byte-count divisibility
by `sizeof(T)`. Fixed-extent spans also require exactly `N` elements, without truncation;
`N == 0` requires empty content. Borrows and ownership transfers check alignment; value
and owning copies do not require source-address alignment. Empty borrows need no alignment,
as specified in [array checks](flexarray.md#checks-and-failures).

Binary codecs use the arrays' [supported element types](flexarray.md#supported-elements),
optionally const for borrowed elements, and their [lifetime contract](flexarray.md#lifetimes).
Writes and owning copies/transfers establish destination object lifetimes using array
machinery. Borrowed reads do not start or end lifetimes: non-empty non-byte borrows require
compatible live objects. Byte borrows access object representations. Byte-owner implicit
object creation permits a binary write followed by a borrow of the original type, as above,
or parser-filled bytes borrowed as the serialized native type when its representations are valid.

Valid native representations and object lifetimes are unchecked caller preconditions.
Size and alignment checks alone do not authorize unrelated retyping or simultaneous
incompatible typed views. Recreate objects through the array operations before unrelated
retyping, or make an independent owning copy. Native binary conversion does no endian conversion.

### Borrowing and constness

- Const Trees require explicitly const binary element types, such as `int const&`,
  `std::span<int const>` or `bq::flexarray_ref<int const>`. A mutable request is not silently
  changed to a const result.
- Rvalue Trees, const or not, cannot produce borrowed scalar references, spans, string views,
  array views or refs. Value and owning reads remain available.
- Borrows do not extend lifetimes. Follow the [ref](flexarray.md#ref),
  [view](flexarray.md#view) and [cast lifetime](flexarray.md#lifetimes) invalidation rules.
  In particular, a retyped ref is not a permanently valid handle across structural changes
  through other handles; ownership transfer invalidates earlier typed access.

### Ownership and allocators

The following summarizes the [owning-cast](flexarray.md#allocators-of-owning-casts) and
[owner allocator](flexarray.md#allocators) rules. Compatible families rebind to the same
byte allocator type, including alignment. Ref requests require compatible families;
use `bq::pmr::flexarray_ref<T, Tag>` for a PMR Payload.

| Operation | Allocator and storage | Successful source state |
| --- | --- | --- |
| Lvalue or const-rvalue owning read | Result allocator from source for compatible families, otherwise default-constructed; copy | Unchanged |
| Non-const rvalue owning read, compatible family | Result allocator from source; transfer after cast checks | Empty, retaining allocator |
| Non-const rvalue owning read, incompatible family | Default-constructed result allocator; copy | Valid, contents and size unspecified |
| `put(array_lvalue)`, compatible family | Copy-assignment propagation selects source allocator when enabled, otherwise retain destination allocator; copy | Unchanged |
| `put(array_rvalue)`, compatible family | Move-assignment propagation; transfer if propagating or equal, otherwise copy with destination allocator | Empty on transfer; valid with unspecified contents and size on copy |
| `put(array)`, incompatible family | Retain destination allocator; copy | Lvalue unchanged; rvalue valid with unspecified contents and size |
| `put(ref)`, `put(view)`, `put(span)` | Retain destination allocator; copy | Owner unchanged unless it is itself the destination |
| `ref.extract()` then `put(owner)` | Extraction keeps source allocator; insertion follows owning-array rules | Original owner empty; extracted owner follows insertion rules |

Const rvalue array writes use the lvalue copy rules. Scalar and string writes retain the
destination allocator. Owning string reads use a default-constructed string allocator,
independently of the Payload's allocator.

PMR owning reads with compatible families retain the source resource, even for lvalue
copies; they do not use copy construction's default-resource selection. Writes to an
existing PMR Payload retain its destination resource: equal resources permit transfer,
unequal resources require a copy. Keep resources alive for their allocations.

Transfer empties only the selected Payload, preserving its Children and Entry keys.
Structural-check and allocation failures leave the operation's source unchanged; built-in
replacement also preserves destination contents and allocator on failure. Extraction is
already committed before insertion: a failed insertion leaves the extracted owner intact
but does not restore the original owner.

## Numeric text

Plain reads/writes of the following types parse/format narrow decimal text:
`signed char`, `unsigned char`, `short`, `unsigned short`, `int`, `unsigned int`, `long`,
`unsigned long`, `long long`, `unsigned long long`, `float`, `double`, `long double` and
`bool`. Floating-point support requires the standard library's corresponding `charconv`
overloads. Typedefs follow their underlying types; enums, `std::byte` and extended numeric
types are not admitted through implicit conversions.

- Integers use base 10. Signed types permit a leading minus; a leading plus is rejected.
  Unsigned types reject a minus. There is no hexadecimal prefix interpretation.
- Floating point uses `from_chars` syntax and general-format `to_chars`, including
  exponent forms and supported infinity/NaN spellings. A leading plus is rejected.
- Booleans accept and emit exactly lowercase `true` and `false`, not `0` and `1`.
- Parsing consumes all input: empty content, whitespace and trailing characters fail.
  Range errors report `out_of_range`; there is no trimming or locale processing.
- Numeric bytes are narrow ASCII-compatible text. Wide-character storage is not detected
  or transcoded for numeric parsing.

Use `bq::bin` to override text interpretation. Reference requests always borrow binary
objects, including references to numeric and character types.

## Strings and character scalars

Owning `std::basic_string<C, Traits, A>` reads and writes, and borrowed
`std::basic_string_view<C, Traits>` reads and writes, support `char`, `wchar_t`, `char8_t`,
`char16_t` and `char32_t`. This includes `std::string`, `std::wstring`, `std::u8string`,
`std::u16string`, `std::u32string` and their view types. Owning reads copy, even from
rvalues, and require a default-constructible string allocator. String views are read-only
borrows from mutable or const lvalue Trees.

Strings store native code units without transcoding, encoding detection or Unicode
validation. Reads check byte-count divisibility by `sizeof(C)`; view reads also check
alignment and obey the borrowing/lifetime rules above. Owning reads can copy unaligned
bytes. Empty Payloads are valid empty strings.

| Write input, mutable or const | Stored code units |
| --- | --- |
| Raw character pointer | Before the first NUL; requires a non-null pointer to a valid terminated string |
| Raw `C[N]`, including literals | All `N`, omitting exactly one final code unit if it is NUL |
| String or string view | Exactly the explicit length, including embedded and trailing NULs |
| Span or array view | Exactly the explicit length under binary write rules |

No terminator is appended. Arrays retain their bound and never scan past it; literals
and named arrays use the same rule. To retain a final array NUL, pass an explicit-length
view or span. A null raw pointer does not mean empty content.

```cpp
#include <bq/tree.hpp>
#include <bq/flexarray_codec.hpp>
#include <cassert>
#include <string>
#include <string_view>

int main() {
    bq::tree<bq::flexarray<std::byte>> t;
    t.put("a\0b");                                // Three code units, including NUL.
    assert(t.as<std::string>().size() == 3);
    const char text[] = {'a', '\0', 'b', '\0'};
    t.put(std::string_view{text, 4});               // All four code units.
    assert(t.payload().size() == 4);
    const char* pointer = text;
    t.put(pointer);                               // Only 'a'.
    assert(t.as<char>() == 'a');
    t.put('\0');                                  // One NUL, not empty content.
    assert(t.payload().size() == 1);
    t.put(u"hello");
    assert(t.as<std::u16string>() == u"hello");
    t.put("hello");
    auto view = t.as<std::string_view>();
    t.put(view.substr(1));                         // Alias-safe replacement: "ello".
    assert(t.as<std::string>() == "ello");
}
```

Plain scalars of the five character types read/write exactly one native code unit,
including NUL. Reads require exactly `sizeof(C)` bytes but no source-address alignment.
Valid representations remain a caller precondition. Plain `char` is a character regardless
of platform signedness; `signed char` and `unsigned char` instead use numeric text with
their own ranges. `bq::bin` still selects binary interpretation for all supported types.

## Path writes and replacement

Built-in replacement is alias-safe and strongly exception-safe, including when an input
view aliases the selected Payload. Old contents remain usable until potentially failing
work succeeds. This can use staged storage or a safe same-size in-place write; callers
must not assume every write allocates or preserves earlier borrows.

For `put(path, value)`, the input must remain valid through Resolution and encoding. Tree
does not stage it before Resolution. Creating an Entry in relocating Children can invalidate
a reference to another Tree's Payload object. Make an independent owner first, or explicitly
extract one:

```cpp
#include <bq/tree.hpp>
#include <bq/flexarray_codec.hpp>
#include <cassert>
#include <utility>

int main() {
    bq::tree<bq::flexarray<std::byte>> root;
    root.put(bq::append(), bq::bin(42));
    auto source = root.at(bq::nth(0)).payload();    // Independent owning copy.
    root.put(bq::append(), std::move(source));
    auto extracted = root.at(bq::nth(0)).as<bq::flexarray_ref<int>>().extract();
    root.put(bq::append(), std::move(extracted));
    assert(root.at(bq::nth(0)).payload().empty());
    assert(root.as<bq::bin<int>>(bq::nth(2)) == 42);
}
```

A view of an allocation and a reference to its owner object have different invalidation
rules. Establish that a view survives Resolution from the Children and Payload contracts;
do not assume all same-Tree views survive. Alias-safe encoding applies once Resolution
finishes with a valid input.

Whole-path writes are not transactional. Resolution creates Entries as it goes: when a later
Segment, Locator or allocation fails, the Entries created before the failure remain, and their
insertions can already have invalidated references. Entries created by Resolution are not
removed when encoding fails. Extraction before Resolution is not rolled back. Custom codecs
specify their own mutation guarantees.

## Custom codecs

Tree uses dependent, unqualified argument-dependent lookup (ADL) on the selected Payload:

- `decode_payload(payload, bq::type_tag<T>{})` returns
  `std::expected<Result, bq::conversion_failure>`. `type_tag<T>` dispatches on the request
  type; it is separate from array semantic tags.
- `encode_payload(payload, value, bq::encode_tag{})` returns exactly
  `std::expected<void, bq::conversion_failure>`. This tagged form takes precedence when
  it qualifies; otherwise Tree tries `encode_payload(payload, value)` with the same exact
  return-type requirement. Only the chosen encoder runs. Failure or an exception does not
  retry the other form.
- Return expected conversion failures rather than throwing them. Allocation failures and
  unrelated exceptions may propagate. Constrain unsupported operations out.
- Use `std::reference_wrapper<U>` for reference results: C++23 `expected` cannot store
  `U&`. Tree implements the read policies and reference unwrapping around the codec.

Put codecs in a namespace associated with the Payload or value/request type. The tags also
associate namespace `bq`, allowing codecs there for standard-library Payloads and values
without adding declarations to `std`. They do not search unrelated namespaces. Codec
headers may follow the generic Tree header, but declarations must precede the first
instantiation that checks or uses the conversion; definitions follow ordinary C++ rules.

Every borrowing codec must reject rvalue Payloads and preserve source constness in its
constraints. A `Payload const&` overload alone is insufficient because it accepts rvalues.
Tree does not infer borrowing from a result type. Custom borrowed handles remain value
results: optional reads wrap the handle, fallback reads return a handle, and the pointer
policy is unavailable unless the codec returns a reference wrapper.

This complete codec copies text on writes and owning reads, and allows a read-only custom
borrow only from lvalues. Its writes stage the replacement before swapping, so aliased
inputs and allocation failures preserve the old contents until commit.

```cpp
#include <bq/tree.hpp>
#include <concepts>
#include <expected>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <cassert>

namespace app {
struct payload { std::string text; };
struct text_view { std::string_view text; };

template <class P>
    requires std::same_as<std::remove_cvref_t<P>, payload>
          && std::is_lvalue_reference_v<P&&>
auto decode_payload(P&& source, bq::type_tag<text_view>)
    -> std::expected<text_view, bq::conversion_failure> {
    return text_view{source.text};
}

auto decode_payload(payload const& source, bq::type_tag<std::string>)
    -> std::expected<std::string, bq::conversion_failure> {
    return source.text;
}

auto encode_payload(payload& target, std::string_view value, bq::encode_tag)
    -> std::expected<void, bq::conversion_failure> {
    std::string replacement(value);
    target.text.swap(replacement);
    return {};
}
}

int main() {
    bq::tree<app::payload> t;
    t.put(std::string_view{"hello"});
    auto borrowed = std::as_const(t).as<app::text_view>();
    assert(borrowed.text == "hello");
    assert(t.as<app::text_view>(std::nullopt)->text == "hello");
    auto owned = std::move(t).as<std::string>();
    assert(owned == "hello");
    // std::move(t).as<app::text_view>() is constrained out.
}
```
