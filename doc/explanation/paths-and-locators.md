# Paths and Locators

This page explains the two ways to address an Entry, typed Paths and Locator text, and why both
exist.

## Typed Paths are compile-time lists

A **Path** is a list of **Segments** joined with `/`:

```cpp
auto const port = bq::single("server"sv) / bq::single("port"sv);
auto const last = bq::nth("item", -1);
```

The Path type records each Segment. So the compiler checks each step against the operation:
`bq::append` (create a new Entry) is valid in `doc[path]` and `put`, and does not compile in `at`
or `find`. Resolution costs only the lookups: there is no parsing and no allocation.

A Path of run-time length (`std::vector<std::variant<…>>`) would allocate and dispatch for each
Segment, and could check nothing at compile time.

## Locators are text for run time

Paths from configuration, command lines or user input are text. A **Locator** is a Segment that
holds Path text and is interpreted when it is used:

```cpp
doc.at("server/port"_loc);                         // a literal, checked at compile time
doc.at(bq::locator(text_from_user));               // checked when it is used
doc.at(bq::single("net"sv) / bq::locator(text));   // Locators and Segments mix
```

Locator syntax is Barraquito's own: `/` separates components, `key#n` is the nth Entry with a Key,
`$n` the nth child, `key#` any of them. `~0 ~1 ~2 ~3` escape `~ / $ #` inside a Key. The escapes
decode in one step, so the text splits at `/` without an escape-aware scan. It is not JSON Pointer.

### Lazy checks

A Locator is checked component by component as Resolution reaches it. Valid text pays no extra
cost. The consequences:

- A miss early in the text can leave a later syntax error unseen: `find` returns `nullptr`.
- A Locator that you use many times is parsed each time. In a hot loop, use typed Segments.
- A syntax error throws `bq::locator_syntax_error` from every operation, including `find`.

### No text for "append"

There is no Locator text for `append` or `prepend`. Creating a new Entry is an action, not an
address, so it stays a typed Segment. `bqt`, which takes only text, cannot append for this reason.

## Creation has no rollback

`doc[path]` and `put` create missing Entries as Resolution goes. When a later step fails (for
example `ambiguous`), the Entries created before it stay. One traversal serves all operations;
all-or-nothing creation would need a second structure and a second walk.

## Resolution errors

Resolution fails with `bq::resolution_error` and a reason:

| Reason | Cause |
|---|---|
| `missing` | no Entry matches (in `at`) |
| `ambiguous` | a single-Key Segment matches more than one Entry |
| `out_of_range` | an index past the end |
| `exists` | `append` into unique-key Children that already have the Key |

`missing` and `ambiguous` are why `bq::single("item")` differs from `bq::nth("item", 0)`: `single`
states that the Key is unique, and an error tells you when the data does not agree.

## Related

- [Paths reference](../reference/api/path.md)
- [How to address Entries with Paths and Locators](../how-to/document/address-entries.md)
