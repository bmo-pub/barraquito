# `bq::views`

`#include <bq/views.hpp>`

## Typed Payloads: `bq::views::as<T>`

`bq::views::as<T>` is a lazy range adaptor. It reads each Tree of a range with `as<T>()`.
`bq::views::as<T>(policy)` reads each Tree with `as<T>(policy)`.

```cpp
for (int port : t.children("ports"_loc, bq::empty) | std::views::values | bq::views::as<int>) …
for (std::optional<int> port : ports | std::views::values | bq::views::as<int>(std::nullopt)) …
for (int port : ports | std::views::values | bq::views::as<int>(-1)) …
auto ints = std::views::values | bq::views::as<int>;            // compose before a range
auto first = bq::views::as<int> | std::views::take(1);          // compose with std adaptors
```

- The elements must be Trees, for example after `std::views::values`. A range of Entries does not
  compile.
- Without a policy, a failed conversion throws `bq::conversion_error`, as `as<T>()` does. The view
  reads an element when you dereference its iterator, so the exception comes from the loop, not
  from the pipe.
- With a policy, the element is the result of `as<T>(policy)`: `std::nullopt`, `nullptr`
  (reference requests) or a fallback value. See [Payload conversion](payload_conversion.md).
- The adaptor copies the policy into the view, as the `std::views` adaptors copy their arguments.
- `bq::views::as<T>` and `bq::views::as<T>(policy)` are range adaptor closures: they compose with
  `|` with any `std::views` adaptor, before or after.
- A range is a policy only if it converts to `T`, for example `as<std::string>(std::string("x"))`.
  Any other range, for example `as<int>(std::vector<int>{})`, does not compile: give the range with
  `|`.
- Each Tree keeps its constness: on const Trees, borrows must be const (`int const&`, not `int&`).
- The view is `std::views::transform` with a function that calls `as<T>`. It has the same
  category, sizedness and borrowedness (`transform_view` is not borrowed).

### Borrowing types

Any `T` is allowed, also a borrowing type such as `std::string_view`, `bq::flexarray_view` or
`T&`. A borrowed element is valid only while its Tree is not changed. This is the rule of
`as<T>()`.

```cpp
for (std::string_view name : d.children("names"_loc) | std::views::values |
                                 bq::views::as<std::string_view>) …   // do not change d here
```
