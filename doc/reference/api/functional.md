# `bq::noop`

`#include <bq/functional.hpp>`

`bq::noop` is a function object that does nothing. Use it as a placeholder callback.

```cpp
bq::traversal::pre_post(t, bq::noop, g);   // only a post callback
```

- It accepts any arguments, also none, and returns `void`.
- The call is `constexpr` and `noexcept`.
