# Codecs: how values become Documents

This page explains how Barraquito converts C++ values to and from Documents, and why the design uses
free functions and per-call failure policies.

## Where the type lives

A Payload has no type (see [The Document model](document-model.md)). A **Codec** gives it one when
the program reads or writes. A Codec can use the Payload, the Children, or both:

| Kind | Example | Representation |
|---|---|---|
| Payload Codec | `int`, `double`, `bool` | decimal text in the Payload |
| Payload Codec | `std::string`, `std::string_view` | the text bytes |
| Payload Codec | `bq::bin<T>`, `std::span<T>`, `bq::flexarray<T>` | raw bytes |
| Structural Codec | `std::pair`, `std::tuple` | two or more child Entries |
| Structural Codec | your struct | one child Entry per member |

Numbers are text, not binary, so a Document read from JSON or YAML gives the same Payload as one
built in C++. Binary is explicit: `bq::bin(x)` or an array type.

## Codecs are found by ADL

A Codec is a pair of free functions that argument-dependent lookup finds:

```cpp
decode_tree(source, bq::type_tag<my_type>{})   // -> std::expected<my_type, bq::conversion_failure>
encode_tree(target, value)                     // -> std::expected<void, bq::conversion_failure>
```

Reasons for this design:

- The tree type does not depend on any Payload type or on the built-in Codecs. They live in their
  own headers.
- A Codec for a type from another library can live in your namespace, next to the type, without a
  change to Barraquito or to the other library.
- A class specialization (`bq::codec<T>`) or `tag_invoke` would need more code for the same
  result, and members on the Payload would exclude standard types.

The cost: a Codec declaration must be visible before the first `as<T>` or `put` that uses it.

## One Codec, four failure policies

A Codec returns `std::expected` and never throws for an expected failure. The caller chooses
what a failure does, by the last argument of `as`:

```cpp
doc.as<int>(path);                 // throws bq::conversion_error
doc.as<int>(path, std::nullopt);   // returns std::optional<int>
doc.as<int>(path, 4);              // returns the fallback 4
doc.as<bq::bin<vec3 const&>>(path, nullptr);   // returns a pointer or nullptr
```

The tree implements each policy once. So a Codec is written once and supports all four.
Separate members (`try_as`, `as_or`, `as_ptr`) would need more names, or four versions of each
Codec. Throwing Codecs would make routine failures expensive, and the tree could not tell an
expected failure from an unrelated exception.

Not every error follows the policy: Locator syntax errors, allocation failures and exceptions from
inside a Codec always propagate.

## Writes and the existing content

`put` calls `encode_tree`. Each Codec decides what it replaces:

- Payload Codecs replace the Payload and keep the Children.
- Structural Codecs replace their own child Entries, and commit as one step, so a failure leaves
  the old value.

There is no "decode into an existing object". `as<T>` always returns a new value.

## Related

- [Codecs reference](../reference/api/codecs.md), [Payload conversion](../reference/api/payload_conversion.md)
- [How to store your own value type in a Payload](../how-to/conversion/custom-payload-codec.md)
- [How to store a struct as a Sub-document](../how-to/conversion/struct-codec.md)
