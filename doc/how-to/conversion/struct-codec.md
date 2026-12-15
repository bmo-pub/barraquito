# Store a struct as a Sub-document

Use this guide to read and write a struct as a group of Entries, one per field, so that the data
stays readable in JSON or YAML:

```json
{"server": {"host": "example.org", "port": "8080"}}
```

For a struct that you store as raw bytes, use `bq::bin` instead (see
[Store binary arrays in a Document](../document/store-binary-arrays.md)).

## Write a Codec for the struct

```cpp
#include <bq/doc.hpp>

namespace app {

struct endpoint {
    std::string host;
    int port = 80;
};

inline auto decode_tree(bq::doc const& source, bq::type_tag<endpoint>)
    -> std::expected<endpoint, bq::conversion_failure> {
    using namespace bq::literals;
    auto host = source.as<std::string>("host"_loc, std::nullopt);
    if (!host) {
        return std::unexpected(bq::conversion_failure{bq::conversion_reason::missing_field});
    }
    auto const* port = source.find("port"_loc);
    if (!port) {
        return endpoint{*std::move(host)};                       // default port
    }
    return decode_tree(*port, bq::type_tag<int>{}).transform([&](int number) {
        return endpoint{*std::move(host), number};               // a bad port is an error
    });
}

inline auto encode_tree(bq::doc& target, endpoint const& value)
    -> std::expected<void, bq::conversion_failure> {
    using namespace bq::literals;
    target.put("host"_loc, value.host);
    target.put("port"_loc, value.port);
    return {};
}

} // namespace app
```

Use it:

```cpp
d.put("server"_loc, app::endpoint{"example.org", 8080});
app::endpoint const server = d.as<app::endpoint>("server"_loc);
```

## Choose how to handle each field

| Field rule | Code |
|---|---|
| Required | read with `std::nullopt`; return `missing_field` when it is empty |
| Optional, but must be valid when present | `find` it; when found, call `decode_tree(*field, bq::type_tag<U>{})` and return its error |
| Optional, a bad value is ignored | `source.as<U>(path, fallback)` |

Use `bq::conversion_reason::invalid_structure` when the fields conflict, for example two
alternatives that are both present.

## Decide what a write keeps

The encoder above writes `host` and `port` and keeps other Entries of the target. When the struct
has optional fields, erase the Entries of the fields that are not set, so that old values do not
stay:

```cpp
if (!value.comment) {
    target.erase(bq::any("comment"));
}
```

To replace the target as a whole, or to leave it unchanged when the encoder fails, build a new Tree
and swap it in. See
[Codec-owned atomic replacement](../../reference/api/codecs.md#codec-owned-atomic-replacement).

## Decode flat option structs with `bq::fieldset`

For a struct of scalar fields (numbers, `bool`, `char`, strings), `bq::fieldset` maps Keys to
members and decodes all of them:

```cpp
#include <bq/codec/fieldset.hpp>

struct limits {
    std::size_t max_depth = 64;
    bool strict = false;
    char separator = ',';
};

inline constexpr bq::fieldset limits_fieldset{
    std::pair{"max_depth", &limits::max_depth},
    std::pair{"strict", &limits::strict},
    std::pair{"separator", &limits::separator},
};

auto const settings = bq::make_doc({{"max_depth", "8"}, {"strict", "true"}});
std::expected<limits, bq::conversion_failure> const parsed =
    bq::decode_fieldset<limits>(settings, limits_fieldset);
```

- Fields that are missing keep their default values. Give other defaults as the third argument:
  `bq::decode_fieldset<limits>(settings, limits_fieldset, limits{.max_depth = 9})`.
- A Key that is not in the fieldset fails with `invalid_structure`. A value that does not decode
  fails with its own reason.

## Store pairs and tuples

`std::pair` and `std::tuple` already have a Codec: one Entry with an empty Key per element.

```cpp
d.put(std::pair{1, std::string("one")});
auto [number, name] = d.as<std::pair<int, std::string>>();
```

## Related

- [Codecs](../../reference/api/codecs.md): the contract, structural decoding and encoding
- [Store your own value type in a Payload](custom-payload-codec.md)
