# Store your own value type in a Payload

Use this guide to make `as<T>()` and `put()` work with a type of your own that fits in one Payload,
for example an enum stored as its name.

You write a **Codec**: two free functions that Barraquito finds by argument-dependent lookup.

## Write the Codec

Put the functions in the namespace of your type:

```cpp
#include <bq/doc.hpp>

#include <expected>
#include <string_view>

namespace app {

enum class color { red, green, blue };

inline constexpr std::string_view color_names[] = {"red", "green", "blue"};

template <class Tree>
    requires std::same_as<typename std::remove_cvref_t<Tree>::payload_type, bq::flexarray<std::byte>>
auto decode_tree(Tree&& source, bq::type_tag<color>)
    -> std::expected<color, bq::conversion_failure> {
    auto const text = source.template as<std::string_view>(std::nullopt);
    for (std::size_t i = 0; text && i < std::size(color_names); ++i) {
        if (*text == color_names[i]) {
            return color(i);
        }
    }
    return std::unexpected(bq::conversion_failure{bq::conversion_reason::invalid_text});
}

template <class Tree>
    requires std::same_as<typename Tree::payload_type, bq::flexarray<std::byte>>
auto encode_tree(Tree& target, color value) -> std::expected<void, bq::conversion_failure> {
    target.put(color_names[std::size_t(value)]);
    return {};
}

} // namespace app
```

- `decode_tree(source, bq::type_tag<T>)` reads a `T` from the Tree. It returns the value, or a
  `bq::conversion_failure` with a reason.
- `encode_tree(target, value)` writes the value. It returns `{}` or a failure.
- The `requires` clause limits the Codec to Trees with byte Payloads: `bq::doc`, `bq::pmr::doc`
  and the nodes of a `bq::doc_view`. A `bq::doc_view` node has a different Payload type
  (`bq::flexarray_view<std::byte const>`); add it to the constraint if you read views.
- Reuse the built-in Codecs inside your own: here `as<std::string_view>` and `put(text)`.

## Use it

```cpp
using namespace bq::literals;

bq::doc d;
d.put("theme/accent"_loc, app::color::green);           // stores the text "green"
app::color c = d.as<app::color>("theme/accent"_loc);
auto maybe = d.as<app::color>("theme/bad"_loc, std::nullopt);   // empty on failure
```

Every read policy works: the exception, `std::nullopt`, and a fallback value. You write the Codec
once.

## Check

- Declare the Codec before the first call that uses it.
- Put it in the namespace of the type. For a type that you do not own (for example a standard
  type), put it in namespace `bq`. Never add it to `std`.
- Give the functions explicit return types. A deduced return type makes the compiler instantiate the
  body when it only checks whether the Codec exists.
- A decoder that returns a borrowed result (a view or a reference) must reject rvalue Trees. See
  [Borrowing and value category](../../reference/api/codecs.md#borrowing-and-value-category).

## Related

- [Store a struct as a Sub-document](struct-codec.md)
- [Codecs](../../reference/api/codecs.md)
- [Payload conversion](../../reference/api/payload_conversion.md): the built-in Codecs
