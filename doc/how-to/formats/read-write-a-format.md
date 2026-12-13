# Read and write a Format

Use this guide to read input into a Document and write a Document out, with a Format that you know
at compile time. To choose the Format at run time, see
[Choose a Format at run time](choose-format-at-runtime.md).

## Read input

Include the header of the Format and call `read` on its object:

```cpp
#include <bq/format/json.hpp>

using namespace std::string_view_literals;

auto const parsed = bq::json.read(R"({"server": {"port": 8080}})"sv);   // std::expected
if (!parsed) {
    std::cerr << "line " << parsed.error().line << ", column " << parsed.error().column << ": "
              << parsed.error().code.message() << '\n';
    return;
}
bq::doc const config = *parsed;
```

- The Format objects are `bq::bqd`, `bq::bqz`, `bq::json`, `bq::yaml`, `bq::toml`, `bq::xml`,
  `bq::cbor`, `bq::msgpack`, `bq::ubjson`, `bq::bson`, `bq::csv` and `bq::ue_ini`. Each is in
  `<bq/format/<name>.hpp>`.
- `read` never throws, except when an allocation fails. It returns the error with its position:
  `offset` for every Format, and `line` and `column` for text Formats.
- A text Format reads a `std::string_view`, a `std::string` or any contiguous range of `char`. A
  binary Format reads a range of `std::byte`, `char` or `unsigned char`, for example a
  `std::vector<std::byte>` or a `bq::mapped_file`. Every Format also reads a `std::istream&`.

## Write output

```cpp
std::string out;
auto const written = bq::json.write(
    config, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel));

bq::json.write(config, std::cout);                   // a stream
```

To append to a container, pass a `subrange` of a back inserter, as above. A container on its own is
a fixed-size output range: an empty one fails at once with `sink_full`.

## Configure a Format

Each Format has `read_options` and `write_options`. Give them as designated initializers:

```cpp
auto const limited = bq::json.read(text, {.max_depth = 16});
bq::json.write(config, std::cout, {.indent = 2, .final_newline = true});
bq::yaml.write(config, std::cout, bq::profile::native, {.indent = 4});
```

When you give a Profile, it comes before the options. Each Format page lists its options, for
example [JSON](../../reference/formats/json.md#options).

With the Multiplexer, give the same options as **Settings**: a Document with one Sub-document per
Format name. Values are text:

```cpp
auto const settings = bq::make_doc({
    {"json", {{"indent", "2"}, {"final_newline", "true"}}},
    {"yaml", {{"indent", "4"}}},
});
bq::mux.write(config, std::filesystem::path("out.json"), bq::format::id::detect, {}, settings);
```

To use the same Settings for every call on a thread, install them:

```cpp
bq::format::scoped_settings const scope(settings);   // until the end of the scope
bq::mux.write(config, std::filesystem::path("out.json"));
```

`bq::format::set_default_settings(settings)` sets them for the whole process.

## Handle errors

Compare a code with a shared condition to handle all Formats the same way:

```cpp
if (!limited && limited.error().code == bq::format::errc::depth_limit) {
    // the input is deeper than max_depth
}
```

| Condition | Typical cause |
|---|---|
| `syntax` | the input is not valid in the Format |
| `depth_limit`, `entry_limit`, `size_limit` | the input is larger than a limit |
| `invalid_text` | ill-formed UTF-8 where the Format needs text |
| `unsupported` | valid input that the Profile cannot map, for example a mapping as a YAML Key |
| `invalid_value` | a Document that the writer cannot express, or an invalid write option |
| `sink_full` | the output range is full |

## Raise a limit for trusted input

The default limits protect against hostile input. Raise them for large trusted files, or set
`0` for no limit:

```cpp
auto const big = bq::json.read(text, {.max_depth = 256, .max_entries = 0});
```

## Related

- [Formats: common rules](../../reference/formats/common.md): inputs, outputs, errors, limits and
  common options
- [Multiplexer](../../reference/formats/mux.md): Settings
