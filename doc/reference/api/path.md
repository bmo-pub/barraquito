# Paths: `at`, `find`, `[]` and `erase`

`#include <bq/tree.hpp>` (or `<bq/path.hpp>` for Paths alone)

A **Path** is a sequence of zero or more **Segments** that leads from a **Tree** to itself or one
of its **Descendants**. Each Segment leads to one **Entry**: a typed Segment selects it among a
Tree's **Children**, and a **Locator** can lead several levels down. To resolve a Path is to follow
it to the Tree it leads to, or to a miss. An empty Path leads to the starting Tree.

```cpp
using namespace std::string_view_literals;
static constexpr auto timeout = bq::single("net"sv) / bq::single("timeout"sv);

bq::assoc_tree<std::string, int, string_hash, std::equal_to<>> config = load();
int& seconds = config.at(timeout).payload();               // throws bq::resolution_error on a miss
auto* item = config.find(bq::nth("item", -1));             // nullptr on a miss
config[bq::single("net"sv) / bq::single("retries"sv)].payload() = 3;  // creates on a miss
config[bq::append("item"sv)].payload() = 13;               // always adds a new Entry
config.erase(bq::nth("item", 0));                          // false on a miss
```

## Segments

| Segment          | Selects                                                          | Children need                     |
|------------------|------------------------------------------------------------------|-----------------------------------|
| `bq::any(k)`     | any Entry with key `k` (which duplicate is unspecified)          | `find`                            |
| `bq::single(k)`  | the only Entry with key `k`; two or more is `ambiguous`          | `equal_range`                     |
| `bq::nth(i)`     | the Entry at position `i`; negative `i` counts from the end      | random access                     |
| `bq::nth(k, i)`  | the `i`-th Entry with key `k` in sequence order; negative from the end | `equal_range`, random access, `key_eq`¹ |
| `bq::append(k)`  | a new Entry with key `k` at the end (a hint where the Children control the order) | map-like Children |
| `bq::prepend(k)` | a new Entry with key `k` at the start                            | map-like, sequence-ordered Children |
| `bq::append()`   | a new Entry at the end; on map-like Children its key is value-initialised | sequence-ordered Children |
| `bq::prepend()`  | a new Entry at the start; on map-like Children its key is value-initialised | sequence-ordered Children |

¹ `key_eq` is not needed when `equal_range` returns the Children's own iterators (sorted
Children such as `std::flat_multimap`): then the Entries with the key are adjacent in sequence
order.

- Keys are stored by value (decayed), except character text: a character array or a raw pointer to
  `char`, `wchar_t`, `char8_t`, `char16_t` or `char32_t` becomes a borrowed
  `std::basic_string_view` (`bq::single("a")` is a `bq::single_segment<std::string_view>`). An array
  is measured up to its first null within its bound; a pointer must point to a null-terminated
  string and is measured once. The storage must outlive the Segment and stay unchanged. Pass
  `std::string_view` or `std::ref` to borrow other keys; a `std::string` is copied or moved.
- Lookup is heterogeneous when the Children support it (a transparent `key_compare`, or a
  transparent `hasher` and `key_equal`). Otherwise a string view or string key of another type is
  converted to the Children's `key_type` once per lookup, as a `char const*` key was before. A
  transparent comparator that accepts `char const*` but not `std::string_view` needs an explicit
  `std::string` key. Such Children do not constrain their lookup members, so a literal key fails to
  compile inside the Children rather than being rejected by the operation's constraints.
- The iterators of `equal_range` must be explicitly convertible to the Children's iterator
  (`std::map` and `bq::ordered_multimap` satisfy this).
- An Entry maps to its Tree as `.second` for pair elements, or directly for plain Children.
- Sequence-ordered Children keep Entries in the order they are added (`std::vector`, `std::list`,
  `bq::ordered_multimap`, `bq::ordered_map`). `std::map`, `std::unordered_map` and `flat_map`
  control the order themselves.
- `append` and `prepend` are creating Segments: they are valid only in `t[p]`. In `at`, `find` and
  `erase` they do not compile in a typed Path. In a dynamic Path (`bq::dynamic_path`), these
  operations fail at run time with `creation_not_allowed`.

## Paths

- Build Paths with `operator/`: `bq::single("a") / bq::any("b") / bq::nth(2)`, or directly:
  `bq::path{bq::single("a"), bq::any("b"), bq::nth(2)}`. One Segment alone is a Path. `operator/`
  is defined only for `bq` Segments and Paths.
- A Path owns its Segments. `operator/` and `bq::path{...}` copy lvalue operands and move rvalue
  operands, so a named Path or Segment stays usable and independent of the result.
- `bq::self` is the empty Path `bq::path<>{}`. It selects the Tree where Resolution starts, and
  `bq::self / p` and `p / bq::self` have the same Segments as `p`: `p / bq::self` leads where `p`
  leads, not back to the starting Tree.
- Paths and Segments are `constexpr` and can be named constants.
- The Path type is `bq::path<Segments...>`; its length is fixed at compile time. For Paths
  built at run time, use `bq::dynamic_path<Key>` or a variant `walk_path`; see
  [Traversal](traversal.md#dynamic-paths).

## `at` and `find`

- `t.at(p)` returns the Tree that `p` leads to and throws `bq::resolution_error` on a miss. The
  reference follows the tree: `T&`, `T const&`, or `T&&` for a temporary tree, so
  `auto sub = make_tree().at(p);` moves the Descendant out.
- `t.find(p)` returns `T*`: the Tree that `p` leads to, or `nullptr` on a miss.
  `t.find(p, fallback)` returns `fallback` instead; `&fallback` and (for a const tree)
  `&const_fallback` work. `find` is deleted for a temporary tree, because the pointer would
  dangle; name the tree first.
- `t.find(p, bq::empty)` returns `T const*`: a static empty Tree on a miss. See [`bq::tree`](tree.md)
  ("Children at a Path") for this form and for `t.children(p)`.
- Constness follows the tree. A Path that has a Segment the Children cannot do does not compile.

## `t[p]`: resolve or create

`t[p]` resolves `p` and creates the Entries that are missing. It returns a reference to the Tree it
reached, `T&`, or `T&&` for a temporary tree. It does not compile on a const tree, and it needs a
default-constructible Payload unless the Path is empty (an empty Path creates nothing).

| Segment          | 0 matches          | 1 match | 2 or more matches |
|------------------|--------------------|---------|-------------------|
| `any(k)`         | creates            | selects | selects any one   |
| `single(k)`      | creates            | selects | `ambiguous`       |
| `nth(i)`         | `out_of_range`     | selects or `out_of_range` | selects or `out_of_range` |
| `nth(k, i)`      | `missing`          | selects or `out_of_range` | selects or `out_of_range` |
| `append`, `prepend` | always create a new Entry; `exists` if the key is in unique-key Children (`std::map`, `std::unordered_map`, `bq::ordered_map`) | | |

- `any` and `single` create at the end (a hint for sorted or hashed Children). `nth` never creates.
- In `t[p]`, `any(k)` and `single(k)` also need Children that can insert an Entry with key `k`;
  otherwise `t[p]` does not compile.
- A created Tree has a value-initialised Payload, empty Children and the parent's allocator.
- `t[p] = x` creates or replaces.
- **Partial creation.** `t[p]` inserts each missing Entry into the tree as soon as it reaches it,
  then continues from the new Entry. If a later Segment fails, a Locator has a syntax error, or a
  Payload constructor or an allocation throws, the Entries created before the failure stay in the
  tree; nothing is rolled back. A failure before the first insertion changes nothing.
- Each insertion has only the Children's own exception guarantee: strong for node-based Children
  (`std::list`, `std::map`, `bq::ordered_multimap`) and at the end of a `std::vector`, but an
  insertion before the end of vector-like Children (`prepend`) is strong only when the Payload's
  move operations do not throw.
- Resolution and assignment are separate steps. The assignment in `t[p] = x` is not covered: if it
  throws, the new Entry keeps a value-initialised Tree.
- `t[p]` can throw `bq::resolution_error` (`ambiguous`, `out_of_range`, `missing`, `exists`), unlike
  `std::map::operator[]`.
- Through a `bq::dynamic_path`, `t[p]`, `put(p, …)` and `t(p, …)` create as the equal typed Path,
  with the same errors, logical depths and partial creation.

## `erase`

`bool t.erase(p)` removes the one Entry selected by the last Segment and returns `true`. On a miss
at any depth (`missing`, `ambiguous`, `out_of_range`, `creation_not_allowed`) it returns `false` and
does not throw. With `any(k)` and duplicates it removes one of them (which one is unspecified). To
remove every Entry with a key, use `children().erase(k)`. It does not compile on a const tree, or
with an empty Path: the receiving Tree has no owning Entry. A Path whose length is known only at run
time and is empty (the root's [`to_path()`](traversal.md#to_path)) erases nothing and returns
`false`. `t.erase(p / bq::self)` is `t.erase(p)`.

## References and copies

- **Stability.** There is no guarantee beyond the Children's own invalidation rules. For example,
  `t[p]` or `erase` on `std::vector` Children can invalidate references to sibling Trees and their
  Descendants. A `t[p]` that throws can also have invalidated references through the insertions it
  made before the failure.
- **Copy** a Descendant through a temporary: `auto v = t.at(p); t[q] = std::move(v);`.
  **Move** it: the same, then `t.erase(p)`.
- `t[q] = t.at(p)` is undefined behaviour with `std::vector` Children: creating along `q` can
  reallocate and leave the reference from `at(p)` dangling.

## Locators: Segments from text

`bq::locator(text)` makes a Locator: a Segment written as text and interpreted when it is used. It
can be used alone or anywhere in `/` composition with Segments, Paths and other Locators, and it
leads to one destination:

```cpp
config[bq::single("net"sv) / bq::locator("timeout/seconds#1"sv) / bq::single("value"sv)];
auto* port = config.find(bq::locator(user_input));     // nullptr on a miss
config[bq::locator("net/servers") / bq::append("server") / bq::locator("port")].payload() = 80;
config.erase(bq::locator("item#-1"));
```

The text is split at every `/`; each component leads one level down, like its typed Segment:

| Component  | Typed Segment    |
|------------|------------------|
| `key`      | `single(key)`    |
| `key#`     | `any(key)`       |
| `key#i`    | `nth(key, i)`    |
| `$i`       | `nth(i)`         |
| empty      | `single("")`     |
| `#`, `#i`  | `any("")`, `nth("", i)` |

- Leading, trailing and adjacent `/` give empty components. Empty text is one empty component; it
  never denotes the Tree itself.
- Indices are `-`? followed by ASCII digits, in the range of `std::ptrdiff_t`. Leading zeros and
  `-0` are accepted; `+`, spaces, separators, trailing characters and overflow are not.
- In keys, write `~`, `/`, `$` and `#` as `~0`, `~1`, `~2` and `~3`. Operators are recognized
  before keys are decoded, and decoding is done once: `~01` is the key `~1`, `~20` is the key `$0`.
  An unescaped `$` is valid only at the start of a component. Unknown or truncated escapes,
  repeated `#`, and `$` without an index are syntax errors.
- There is no text for `append` and `prepend`; compose the typed Segments.
- Text can be `char`, `wchar_t`, `char8_t`, `char16_t` or `char32_t`. Other code units are kept as
  they are: no transcoding, no Unicode normalization. Null code units in an explicit view or string
  are key content.

**Scope.** Locators work only with Trees whose Children are a `bq::ordered_multimap` (as in
`bq::assoc_tree` and `bq::pmr::assoc_tree`) or a `bq::ordered_map`, with a key that is a
`std::basic_string` of the text's character type. Other Children (including standard maps), other
keys and a different character type do not compile. Typed Segments keep their broader support.

**Ownership.** `bq::locator(s)` copies an lvalue `std::basic_string` and moves an rvalue one. An
explicit `std::basic_string_view`, a character array or a pointer is borrowed: the text must outlive
the Locator and must not change while it is used. A Locator is a value: copies and moves are
independent (the type is `bq::locator_segment<Text>`; `text()` returns the text).

**Failures.**

- A syntax error throws `bq::locator_syntax_error` (derived from `std::invalid_argument`) from
  every operation, including `find` and `erase`. `offset()` is the code-unit offset of the error in
  the text of that Locator.
- Validation is deferred: a Locator checks a component only when resolution reaches it. A miss
  earlier in the Path can therefore leave malformed later text unexamined. A `_loc` literal is
  also checked at compile time (see below).
- Other failures are those of the equivalent typed Path: `resolution_error`, `nullptr` or the fallback,
  or `false`. `depth()` counts levels as in that typed Path: a Locator counts one level per
  component.
- `t[p]` creates as it goes, also through Locators: Entries created before a later failure,
  including a syntax error in a later component or Locator, stay in the tree.

**Literals.** `"text"_loc` makes a Locator whose syntax is checked at compile time. The suffix is
in `bq::literals` (declared with `bq::locator`, available through `<bq/path.hpp>` and
`<bq/tree.hpp>`); it is not global, so import it first:

```cpp
using namespace bq::literals;          // or: using bq::literals::operator""_loc;

constexpr auto target = "users/alice"_loc;
auto* port = config.find(bq::single("settings") / "network/ports#1"_loc);
```

- `"..."_loc`, `L"..."_loc`, `u8"..."_loc`, `u"..."_loc` and `U"..."_loc` give
  `bq::locator_segment<std::basic_string_view<CharT>>` for `char`, `wchar_t`, `char8_t`,
  `char16_t` and `char32_t`: the same type as `bq::locator` of a view. The view borrows the
  literal's static storage. The result is one Locator with the original text, used and composed
  like any other.
- Every component is checked when the literal is compiled, including components that Resolution
  might never reach. Malformed text, such as `"users/alice#x"_loc`, does not compile, also when
  the variable is not `constexpr` or the expression is in a branch that is never taken. The
  compiler reports a failed constant evaluation; no error offset is guaranteed.
- Only syntax is checked. Whether the Entries exist, ambiguity and index bounds still depend on
  the Tree, and Resolution parses the text again on each use, as for `bq::locator`. `bq::locator`
  keeps its deferred validation.
- The text is the full literal without the final null. Null code units in it are key content:
  `"a\0b"_loc` is the three-unit key, like `bq::locator(std::string_view("a\0b", 3))`, but
  `bq::locator("a\0b")` stops at the first null and is the key `a`.

**Cost.** Constructing a Locator only stores the text. Resolution parses the components as it
reaches them and allocates nothing for unescaped keys: a key is a view into the text. A component
with escapes builds one decoded string. Children without heterogeneous lookup convert each view to
their `key_type`, which can allocate. Depths are computed only when reporting a failure.
Reusing a Locator parses its text again on each use.

## `bq::resolution_error`

Derived from `std::out_of_range`. `depth()` is the number of levels resolved before the failure
(0 when the first level fails); each typed Segment is one level. `reason()` is a `bq::resolution_errc`:

- `missing`: no Entry has the key.
- `ambiguous`: `single` found two or more Entries.
- `out_of_range`: the index is outside `[-n, n)`, where `n` is the number of Children (`nth(i)`) or
  of Entries with the key (`nth(k, i)`).
- `exists`: `append(k)` or `prepend(k)` in unique-key Children that already have the key.
- `creation_not_allowed`: a non-creating operation (`at`, `find`, `erase`, `as`) reached an
  `append` or `prepend` alternative of a dynamic Path (`bq::dynamic_path`). `find` returns
  `nullptr` and `erase` returns `false`.

It holds no keys, because keys may not be printable.

## Cost

- `any`: one `find`. `single`: `equal_range` plus a check for a second match.
  `nth(i)`: O(1).
- `nth(k, i)` on sorted Children: one `equal_range`, then O(1).
- `nth(k, i)` on other Children: for `i` of 0 and -1, one pass over the duplicates. Other `i`: a
  scan from the front (or the back for negative `i`) that stops at the match.
- `at`, `find`, `erase` and `t[p]` copy no Segment or key: one Segment and a Path cost the same.
  The path handling allocates nothing, except the message of a thrown `bq::resolution_error`. The
  Children's own lookup can still convert a key or allocate (for example, a `char const*` key
  looked up in `std::string` Children without heterogeneous lookup builds a `std::string`).
- `t[p]` costs the resolution, plus the construction of each missing Tree and one insertion. Each
  created Entry copies (or converts) its key into the Children, also when `p` is a temporary; the
  Path keeps its keys. On unique-key Children, `append(k)` and `prepend(k)` add one `find`.
- Construction: `bq::path{...}` copies each lvalue Segment once and moves each rvalue Segment once.
  `a / b` does the same for the Segments of `a` and `b`; in a chain `a / b / c`, the Segments of
  each intermediate Path are moved again into the next one. Segment factories (`bq::any(k)`, …)
  copy an lvalue key and move an rvalue key.
