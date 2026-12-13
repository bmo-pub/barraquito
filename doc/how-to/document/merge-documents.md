# Merge Documents: defaults, overrides and patches

Use this guide to layer configuration (defaults, then a user file, then command-line values), or to
apply a partial update to a Document.

## Layer Documents

Start from the lowest layer and merge each higher layer over it:

```cpp
#include <bq/doc.hpp>
#include <bq/format.hpp>

using namespace bq::literals;

bq::doc config = bq::make_doc({
    {"server", {{"host", "localhost"}, {"port", 80}}},
    {"log", "info"},
});
config.merge(bq::mux.read(std::filesystem::path("/etc/app.yaml")));
config.merge(bq::mux.read(std::filesystem::path("app.json")));
```

At each level, `merge`:

- replaces the Payload with the Payload of the source, also an empty one;
- merges each source Entry into the destination Entry with the same Key, or adds it when there is
  none;
- keeps the destination Entries that the source does not have.

The Formats of the layers do not matter.

## Merge into one part of a Document

```cpp
config.at("server"_loc).merge(patch);        // the Entry must exist
config["plugins"_loc].merge(patch);          // creates "plugins" when it is missing
```

## Replace a part instead of merging it

`merge` never removes Entries. To replace a Sub-document as a whole, assign it:

```cpp
config["server"_loc] = bq::make_doc({{"socket", "/run/app.sock"}});   // "host" and "port" are gone
```

To remove one Entry before a merge, erase it: `config.erase("server/port"_loc)`.

## Merge from the command line

`bqt` does the same Merge for each Source:

```sh
bqt defaults.yaml /etc/app.yaml app.json -o effective.json
```

See [Convert and merge files with `bqt`](../bqt/convert-files.md).

## Handle repeated Keys

`merge` matches Entries by Key, so repeated Keys can make it ambiguous. It throws
`bq::merge_error`:

| `reason()` | Cause |
|---|---|
| `repeated_source_key` | the source has two Entries with the same Key at a level that is merged |
| `ambiguous_destination` | a source Entry matches two or more destination Entries |

A source branch that has no match in the destination is copied whole, also when it holds repeated
Keys. Arrays (Entries with empty Keys) are the usual case:

| Destination | Source | Result |
|---|---|---|
| no array at the Key | `["c", "d"]` | the source array is added |
| `["a"]` | `["c"]` | `["c"]`: the one element is merged |
| `["a", "b"]` | `["c"]` | `ambiguous_destination` |
| `["a"]` | `["c", "d"]` | `repeated_source_key` |

To replace an array, assign it or erase it before the merge.

## Check

- `merge` is not transactional. When it throws, the changes made before the failure stay. Merge
  into a copy when you must keep the original.
- Source and destination must not overlap: to merge a Document into its own Sub-document, merge a
  copy.
- `config.merge(std::move(layer))` moves Entries instead of copying them.

## Related

- [`bq::tree`: Merge a Tree](../../reference/api/tree.md#merge-a-tree)
