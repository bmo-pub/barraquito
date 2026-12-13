# Read a list of values as a typed range

Use this guide to read the elements of a list (for example a JSON array of numbers) as C++ values,
with standard range algorithms.

## Read every element

```cpp
#include <bq/doc.hpp>
#include <bq/views.hpp>
#include <ranges>

using namespace bq::literals;

for (int port : d.children("ports"_loc) | std::views::values | bq::views::as<int>) {
    // …
}
```

- `children(path)` gives the Entries of the list.
- `std::views::values` gives the child Trees.
- `bq::views::as<int>` reads each Tree with `as<int>()`. It reads an element when the loop reaches
  it. A value that is not an `int` throws `bq::conversion_error` in the loop.

## Skip or replace bad values

Give a policy as for `as<T>`:

```cpp
auto const all = d.children("ports"_loc) | std::views::values;

for (std::optional<int> port : all | bq::views::as<int>(std::nullopt)) { /* empty when bad */ }
for (int port : all | bq::views::as<int>(-1)) { /* -1 when bad */ }
```

## Collect into a container

`bq::views::as` combines with the standard adaptors:

```cpp
std::vector<int> const ports = d.children("ports"_loc) | std::views::values
                             | bq::views::as<int>(-1)
                             | std::views::filter([](int port) { return port > 0; })
                             | std::ranges::to<std::vector>();
```

## Read a list that can be missing

```cpp
for (int port : d.children("ports"_loc, bq::empty) | std::views::values | bq::views::as<int>) { }
```

## Borrow text

`bq::views::as<std::string_view>` borrows each Payload. Do not change the Document while you use
the views.

## Related

- [`bq::views`](../../reference/api/views.md)
- [Payload conversion](../../reference/api/payload_conversion.md)
