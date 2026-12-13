# Keep the types of a JSON, YAML or CBOR file

Use this guide when you edit a third-party file and must write it back with the same types: `8080`
must stay a number, `true` a boolean, and YAML tags and anchors must stay.

The default Native Profile keeps values but not types. The **Interop Profile** keeps the types in
the Document as **Annotations**.

## Read and write with the Interop Profile

```cpp
#include <bq/format/json.hpp>

using namespace bq::literals;

bq::doc d = bq::json.read(text, bq::profile::interop).value();
d.put("port"_loc, 9090);
bq::json.write(d, std::cout, bq::profile::interop);
```

For the input `{"port": 8080, "debug": true}`, the output is `{"port":9090,"debug":true}`. With the
Multiplexer, give `bq::profile::interop` as the Profile argument. With `bqt`, use `-p interop`.

## Read values

Values read as usual: `d.as<int>("port"_loc)` is `8080`. The type is a child Entry with the Key
`$bq:t`:

```text
port        Payload "8080"
  $bq:t     Payload "num"
```

`put` on `port` changes its Payload and keeps the `$bq:t` child, so the type stays.

## Query the type of a node

Use the helpers instead of reading `$bq:` Keys:

```cpp
#include <bq/format/annotation.hpp>

bq::doc const& port = d.at("port"_loc);
bq::annotation::kind(port);        // node_kind::scalar, sequence or mapping
bq::annotation::qualifier(port);   // "num"; empty for a plain string
```

For YAML anchors and aliases, use `bq::format::yaml::anchor(node)` and
`bq::format::yaml::alias(node)` from `<bq/format/yaml/interop.hpp>`.

## Add a typed value

A new Entry has no type: it is a string. To add a number, add the type too. In a Locator, write the
`$` of `$bq:t` as `~2`:

```cpp
d.put("count"_loc, 3);
d.put("count/~2bq:t"_loc, "num");     // JSON: {"count":3}
```

The type names belong to each Format: JSON has `num`, `bool` and `null`; YAML and TOML have `int`
and `float`. See the Interop section of each Format page.

## Write text from a user safely

A raw `put` on an Interop Document takes Document spelling. Text such as `$bq:*name` is an
Annotation, not a string. Escape text that you do not control:

```cpp
d.put("name"_loc, bq::annotation::escaped(user_text));
d.put(bq::single(bq::annotation::escaped(user_key)), value);
```

## Expand YAML aliases

An Interop YAML Document keeps aliases as `$bq:*name`. To get plain copies, dereference it:

```cpp
auto const plain = bq::yaml.read(text, bq::profile::interop, {.dereference = true});
```

## Check

- An Interop Document from one Format does not always write in another Format's Interop Profile:
  the type names differ. Convert it with the Native Profile, or change the types.
- Binary Payloads are not valid JSON strings. The JSON Interop writer fails with `invalid_text` on
  them. Use the Native Profile, which writes them as `{"$b64": "…"}`.

## Related

- [Profiles, Markers and Annotations](../../reference/formats/profiles.md)
- [Native and Interop Profiles](../../explanation/profiles.md)
