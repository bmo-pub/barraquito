# Multiplexer: `bq::mux` and `bq::pmr::mux`

`#include <bq/format.hpp>`

The **Multiplexer** reads and writes Documents in any Format of the **Registry**. It selects the
Format at run time, from a Format identifier or from the extension of a file path. Every call
throws `bq::format::exception` on failure. For the non-throwing API of one Format, use the static
Format objects (`bq::json`, `bq::bqd`, …); see [Formats: common rules](common.md).

```cpp
bq::doc const config = bq::mux.read(std::filesystem::path("app.yaml"));   // Format from ".yaml"
bq::doc const message = bq::mux.read(bytes, bq::format::id::cbor);        // bytes need a Format
bq::mux.write(config, std::filesystem::path("app.json"));
std::string const text = bq::mux.write(config, bq::format::id::toml);    // returns a container
bq::mux.write(config, std::cout, bq::format::id::yaml, bq::profile::interop);
```

## Objects

| Object | Type | Tree |
|---|---|---|
| `bq::mux` | `bq::format::mux::frontend` (= `basic_frontend<bq::doc>`) | `bq::doc` |
| `bq::pmr::mux` | `bq::format::mux::basic_frontend<bq::pmr::doc>` | `bq::pmr::doc` |

Both objects are stateless and `inline constexpr`. They have the same members. Settings are always
a `bq::doc`, also for `bq::pmr::mux`.

## `read`

```cpp
Tree read(std::filesystem::path const& source, format = id::detect, profile = {}[, settings][, allocator]);
Tree read(std::istream& source, format, profile = {}[, settings][, allocator]);
Tree read(std::streambuf& source, format, profile = {}[, settings][, allocator]);
Tree read(R const& bytes, format, profile = {}[, settings][, allocator]);
```

- `R` is a contiguous, sized range of `std::byte`, `char`, `unsigned char` or `signed char` that
  is not an array: `std::string`, `std::string_view`, `std::vector<std::byte>`,
  `std::span<std::byte const>`, [`bq::mapped_file`](../api/mapped_file.md).
- **A string is always content, never a file name.** Only a `std::filesystem::path` names a file.
  `read("app.json")` does not compile: write `"…"sv` for content or `std::filesystem::path("…")`
  for a file.
- Only a path can use `id::detect`. A stream or a byte range needs a Format.
- A regular file of 1 MiB or more is memory-mapped. A smaller file, and a stream, is read into a
  reused thread-local buffer, then parsed.
- **Allocator** (`bq::pmr::mux` only): the last argument, convertible to
  `std::pmr::polymorphic_allocator<>`. The returned Document allocates from it. Without it, the
  Document uses the default resource. `{}` in the profile position selects the default Profile,
  not an allocator.

```cpp
std::pmr::monotonic_buffer_resource arena;
auto from_text = bq::pmr::mux.read(text, bq::format::id::json, &arena);
auto from_file = bq::pmr::mux.read(std::filesystem::path("app.cbor"), &arena);
auto limited = bq::pmr::mux.read(bytes, bq::format::id::cbor, {}, settings, &arena);
```

## `write`

```cpp
void write(Tree const& tree, std::filesystem::path const& sink, format = id::detect, profile = {}[, settings]);
void write(Tree const& tree, std::ostream& sink, format, profile = {}[, settings]);
void write(Tree const& tree, std::streambuf& sink, format, profile = {}[, settings]);
void write(Tree const& tree, C& sink, format, profile = {}[, settings]);   // appends to C
C write<C = std::string>(Tree const& tree, format, profile = {}[, settings]);
```

- `C` is a byte container with `insert(end, first, last)`, for example `std::string` or
  `std::vector<std::byte>`. The container is not cleared first.
- A path Sink: the call checks the Format, the Profile and the Settings first. Then it truncates the
  file and writes in place. A failure during the write can leave a partial file. There is no
  temporary file and no rename.
- `write(tree, "out.json")` does not compile: a string literal is ambiguous. Use
  `std::filesystem::path("out.json")` for a file or `bq::format::id::…` for a Format.

## Format and Profile arguments

| Argument | Values |
|---|---|
| `format` | `bq::format::id::bqd`, `bqz`, `json`, `yaml`, `toml`, `ue_ini`, `xml`, `cbor`, `msgpack`, `bson`, `ubjson`, `csv`; `id::detect` (the default); `bq::format::format_id("name")`; a `bq::format::mux::base const&` |
| `profile` | `{}` (the Format's default Profile); `bq::profile::native`; `bq::profile::interop`; `bq::format::profile_id("name")`; a `bq::format::mux::profile_base const&` |

- The default Profile is the Format's first Profile: Native where the Format has it, else Interop
  (CSV, Unreal INI).
- **Detection** uses the last extension of the file name only, without ASCII case. A file without
  an extension (`.json` has none) is not detected. The content is never examined. Extensions:
  `bqd`, `bqdoc`, `bqz`, `json`, `yaml`, `yml`, `toml`, `ini`, `xml`, `cbor`, `msgpack`, `mpk`,
  `bson`, `ubj`, `ubjson`, `csv`.
- A Format that this build does not contain keeps its `id`. Lookup fails with `unknown_format`,
  and detection fails with `undetected_format`.

## Settings

**Settings** is a `bq::doc` with one Sub-document for each Format, keyed by the Format name. Each
Entry of a Sub-document sets one read or write option of that Format, with the option's name.
Values are text: decimal numbers, `true` or `false`, or an enum name (`lf`, `crlf`).

```cpp
auto const settings = bq::make_doc({
    {"json", {{"indent", "2"}, {"final_newline", "true"}}},
    {"bqz", {{"threads", "0"}, {"max_size", "0"}}},
});
bq::mux.write(tree, std::filesystem::path("out.json"), bq::format::id::detect, {}, settings);
```

Each call uses one Settings Document:

1. the `settings` argument, if given;
2. else the innermost `bq::format::scoped_settings` on this thread;
3. else the process default, set with `bq::format::set_default_settings` (empty at start).

```cpp
namespace bq::format {
class scoped_settings {                              // this thread, until destroyed
public:
    explicit scoped_settings(bq::doc const& settings) noexcept;   // not a temporary
};
void set_default_settings(bq::doc settings);         // atomic swap
std::shared_ptr<bq::doc const> current_settings();   // the Settings that a call would use
}
```

- The layers do not merge: the first one found is used whole.
- The call decodes only the Sub-document of the selected Format. It decodes it on every call.
- The option keys of each Format are in its Options table (for example
  [bqd](bqd.md#settings-keys), [bqz](bqz.md#settings-keys)).
- `unknown_setting`: a key that the Format does not have. `invalid_setting`: a value that does not
  decode, a repeated key, or a Payload on the Format's Sub-document.
- The Profile is a call argument, never a setting.

## Registry

```cpp
namespace bq::format::registry {
registry_t get() noexcept;                 // an immutable snapshot
void add(mux::base const& format);         // adds last, or replaces the Format with the same name
}
```

- `registry_t` has `begin`, `end`, `size`, `find(format_id)` (null when absent) and
  `detect(path)` (null for no extension or no match). A snapshot never sees a later `add`.
- At start the Registry holds the Formats of this build.
- `add` copies the list and swaps it in atomically. `format` must live until the program ends. When
  two Formats declare the same extension, the later one wins detection.
- Each built-in Format is reached as `bq::format::<name>::mux_base()`.

## Custom Formats

A run-time Format derives from `bq::format::mux::base`:

| Member | Meaning |
|---|---|
| `name()` | the Format name, unique in the Registry |
| `extensions()` | the extensions for detection, without the dot |
| `profiles()` | the Profiles; the first one is the default. Each is a `profile_base` with `name()` and `format()` |
| `kind()` | `data_kind::text` or `data_kind::bytes` |
| `check_settings(settings)` | checks the Format's Settings Sub-document before any I/O; default: accepts all |
| `read(read_request const&)` | reads `request.input` into `request.root` |
| `write(write_request const&, text_sink&)`, `write(…, bytes_sink&)` | writes `request.tree` to the Sink |
| `read_pmr`, `write_pmr` (both) | the same for `bq::pmr::doc`; default: fail with `unsupported_tree` |

`bq::format::mux::adapter<F>` (`<bq/format/mux/adapter.hpp>`) makes a `base` from a static Format
object `F`, with Settings decoded into `F`'s option structs. Register a custom Format with
`bq::format::registry::add`.

## Errors

Every call throws `bq::format::exception`, derived from `std::system_error`.

- `error()` returns the `bq::format::mux::error`: `code`, `offset`, `line` and `column` (text
  Formats, from 1), `tree` (the failing node of a write), `format`, `profile`, `name` (the file or
  the Setting), `setting` (the failing Setting).
- `what()` is a compiler-style message: the name, the position, the message, the Format and the
  Profile. For example: `<input>: offset 271: text is not valid WTF-8 (json, interop)`.
- `code().category()` tells the kind of failure: an I/O error (system category), a Format error
  (the Format's category, see [Errors](common.md#errors)), or a Multiplexer error
  (`bq::format::mux::errc`).
- Exception guarantee: basic.

| `bq::format::mux::errc` | Meaning |
|---|---|
| `unknown_format` | no Format in the Registry has this name |
| `unknown_profile` | the Format has no Profile with this name |
| `profile_mismatch` | the Profile object belongs to another Format |
| `undetected_format` | `id::detect` found no Format for the path |
| `unknown_setting` | a Settings key that the Format does not have |
| `invalid_setting` | a Settings value that does not decode |
| `unsupported_tree` | a custom Format that has no `read_pmr` or `write_pmr`, called through `bq::pmr::mux` |

## Limits

`bq::mux` does not build a [Document View](../api/doc_view.md). Use `bq::bqd.view` and
`bq::bqz.view`.

`bq::pmr::mux` with a parallel backend reads serially, because the caller's memory resource may
not be thread-safe. bqz is an exception: its helper threads never touch the Tree.

## Shared state

The Registry, the Settings default, the thread-local stream buffer and the Executor exist once in
each linked copy of the library. A plugin that links its own static copy does not see the Formats
or the Settings of its host.
