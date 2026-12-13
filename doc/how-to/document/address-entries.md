# Address Entries with Paths and Locators

Use this guide to select the Entry that you need: by Key, by position, among repeated Keys, or from
text that a user gives at run time.

## Choose between Segments and Locators

| You have | Use |
|---|---|
| A fixed Path in code | a `_loc` literal (`"server/port"_loc`) or typed Segments (`bq::single("server") / bq::single("port")`) |
| Text from a user or a file | `bq::locator(text)` |
| A Key with any bytes, from a variable | `bq::single(key)` |
| A new Entry | `bq::append(key)`, `bq::prepend(key)`, `bq::append()` |

A `_loc` literal is checked at compile time. Typed Segments never parse text, so they are the
fastest choice in a hot loop.

## Select by Key

```cpp
#include <bq/doc.hpp>

using namespace bq::literals;

int port = d.as<int>("server/port"_loc);          // exactly one "server", exactly one "port"
bq::doc* entry = d.find("server/port"_loc);       // nullptr when it is missing
bq::doc& server = d.at("server"_loc);             // throws bq::resolution_error when missing
bq::doc& created = d["cache/size"_loc];           // creates the missing Entries
```

`"server"` in a Locator is `bq::single("server")`: it fails with `ambiguous` when two Entries have
the Key `server`.

## Select among repeated Keys

A Document can have many Entries with the same Key:

```cpp
auto d = bq::make_doc({
    {"server", {{"host", "a"}, {"port", 80}}},
    {"server", {{"host", "b"}, {"port", 81}}},
});

d.as<std::string>("server#1/host"_loc);    // "b": the second "server"
d.as<std::string>("server#-1/host"_loc);   // "b": the last "server"
d.as<std::string>("$0/host"_loc);          // "a": the first Entry, any Key
d.find("server#/host"_loc);                // any one "server"

for (bq::doc& server : d.children().equal_range("server") | std::views::values) { /* … */ }
d.children().count("server");              // 2
```

| Locator | Typed Segment | Selects |
|---|---|---|
| `key` | `bq::single(key)` | the only Entry with the Key |
| `key#` | `bq::any(key)` | any Entry with the Key |
| `key#i` | `bq::nth(key, i)` | the `i`-th Entry with the Key; negative counts from the end |
| `$i` | `bq::nth(i)` | the Entry at position `i`, any Key |

`equal_range` gives the Entries in any order. To visit them in Document order, iterate over
`d.children()` and compare the Keys.

## Select array elements

Arrays from JSON, YAML and other Formats have Entries with empty Keys. Use an empty Key in the
Locator:

```cpp
auto d = bq::make_doc({{"tags", {{bq::append(), "x"}, {bq::append(), "y"}}}});
d.as<std::string>("tags/#1"_loc);          // "y"
d.as<std::string>("tags/$1"_loc);          // "y"
```

## Use Keys that hold `/`, `#`, `$` or `~`

In a Locator, write `~` as `~0`, `/` as `~1`, `$` as `~2` and `#` as `~3`:

```cpp
d.as<std::string>("a~1b"_loc);             // the Key "a/b"
```

For a Key in a variable, use a typed Segment. It needs no escapes:

```cpp
std::string const key = "a/b";
d.find(bq::single(key));
```

## Add and remove Entries

```cpp
d[bq::append("server")].put("host"_loc, "c");   // a third "server" at the end
d[bq::prepend("first")];                        // a new Entry at the start
d.erase("server#0"_loc);                        // removes one Entry; false when missing
d.children().erase("server");                   // removes every Entry with the Key
```

## Read a list that can be missing

`children(path, bq::empty)` gives an empty list when the Path is missing:

```cpp
for (auto const& [key, port] : d.children("ports"_loc, bq::empty)) { /* … */ }
```

## Handle failures

| Call | On a miss |
|---|---|
| `at(p)`, `as<T>(p)`, `t[p]` (for `single`, `nth`) | throws `bq::resolution_error` with `reason()` `missing`, `ambiguous`, `out_of_range` or `exists` |
| `find(p)` | returns `nullptr` |
| `as<T>(p, std::nullopt)`, `as<T>(p, fallback)` | returns an empty optional or the fallback |
| `erase(p)` | returns `false` |

A Locator with a syntax error throws `bq::locator_syntax_error` from every call, also from `find`.
When the text comes from a user, catch it.

## Related

- [Paths](../../reference/api/path.md): every Segment, the Locator grammar and the cost of each
  call
- [Traversal](../../reference/api/traversal.md#to_locatorbool-shortest--false): make a Locator
  for a Tree that you found in a walk
