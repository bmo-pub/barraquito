# How Formats are designed

This page explains the common design of the Formats: the Format objects, the Multiplexer, errors
and limits.

## Formats are independent

Each Format (JSON, YAML, bqd, …) has its own rules, options and error codes. There are no Format
categories and no rule that spans Formats. Formats share principles, not behavior: the same
option names (`max_depth`, `max_entries`), the same error conditions, and the same call shape.

An earlier design grouped Formats into categories, such as "object Formats". Each category
forced rules that some members did not fit, for example Unreal INI. Independent Formats change
without side effects on each other.

## A Format is an object

`bq::json`, `bq::yaml`, `bq::bqd` and the others are `constexpr` objects with the same members:

```cpp
auto doc = bq::json.read(input, options);
auto result = bq::json.write(doc, output, options);
```

One shared front end implements the overloads for strings, spans, iterators, streams and output
ranges. Each Format implements only its back end, a reader and a writer. So all Formats accept the
same inputs and outputs, and a new Format gets all overloads for free.

Some Formats add members: `bq::bqd.view` and `bq::bqz.view` build a Document View.

## Two error styles

| API | Errors | Use |
|---|---|---|
| Format objects (`bq::json.read`) | return `std::expected`; never throw, except for allocation | the Format is known at compile time |
| Multiplexer (`bq::mux.read`) | throws `bq::format::exception` | the Format comes from a file name or a setting |

Each Format has its own error codes. Each code maps to a shared condition in
`bq::format::errc` (`syntax`, `depth_limit`, `size_limit`, …). So code can check
`error.code == bq::format::errc::depth_limit` for any Format.

Two APIs for the same operation would double the overloads. So the static API has only
`std::expected`, and the Multiplexer is the throwing wrapper.

## The Multiplexer chooses at run time

`bq::mux` selects a Format and a Profile at run time and forwards the call. It holds no Format
code itself: the Registry lists the Formats of this build, and you can add your own.

- **Detection by file extension only.** Content detection is not reliable: JSON is valid YAML,
  TOML and INI both start with `[section]`, BSON has no magic number. A wrong guess would read
  data silently wrong. Streams and byte buffers need an explicit Format.
- **Settings are a Document.** Options come from a `bq::doc` with one Sub-document per Format,
  so they can live in a configuration file. Each call decodes them again; this costs much less
  than the smallest parse.
- **A string is always content.** `bq::mux.read("config.json")` does not compile; use
  `std::filesystem::path` for a file.

## Safe default limits

The readers and the Document destructor recurse. Very deep input could overflow the stack, and
very large input could take all memory. So every reader has limits by default:

| Formats | Depth | Entries |
|---|---|---|
| bqd, bqz, CBOR, MessagePack, UBJSON, BSON | 64 | 4 Mi |
| JSON, YAML, XML, CSV | 64 | 1 Mi |
| TOML, Unreal INI | 32 | 16 Ki |

A deep or large tree is normal in a data Format and suspicious in a configuration Format, so the
defaults differ by use. bqz also limits the decompressed size, because a small file can claim
gigabytes. Raise a limit when your trusted data needs it.

## Text encoding

Each Format chooses its own rule for ill-formed UTF-8. A reader never changes bytes silently,
except to match the reference behavior of its Format.

## Related

- [Formats: common rules](../reference/formats/common.md), [Multiplexer](../reference/formats/mux.md)
- [Profiles: Native and Interop](profiles.md)
- [How to choose a Format at run time](../how-to/formats/choose-format-at-runtime.md)
