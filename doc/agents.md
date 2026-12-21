# Barraquito for coding agents

Rules for writing C++ that uses Barraquito. Each rule is verified against the library. For a
detail, open the linked reference page; [llms.txt](llms.txt) lists every page.

## Model

A **Document** (`bq::doc`) is a tree of **Entries**. Each Entry has a text **Key** (Keys may repeat,
order is kept), a **Payload** of untyped bytes, and Children. Every Entry is a Document too.
Payloads carry no type: the reader states the type at the read (`as<T>`), and a **Codec** converts.
Numbers and Booleans are stored as decimal text (`8080`, `true`); binary data is explicit.

## Build and link

```sh
cd build && scons fetch                                       # once: dependencies into build/dep/
scons -j16 toolchain=gcc variant=release library              # also: bqt, examples, test
g++ -std=c++23 -I$BQ_ROOT/src/root -I$BOOST_ROOT main.cpp $BQ_ROOT/bin/gcc-release/lib/libbarraquito.a
```

- The static library contains lz4, Expat and rapidyaml. Link nothing else.
- `BQ_ROOT` is the source tree. `BOOST_ROOT` is the Boost folder the library was built with
  (`build/dep/boost` after `scons fetch`, or `BQ_BOOST_ROOT`).
- Compile with the Boost headers the library was built with. An undefined symbol
  `bq_boost_<number>` at link time means a Boost version mismatch.
- Shared library: `link=shared`, and define `BQ_SHARED_LINK` in your code.
  See [Integrate](how-to/integrate.md).

## Headers

| Need | Include |
|---|---|
| `bq::doc`, `bq::pmr::doc`, `bq::make_doc`, built-in Codecs, Paths, `_loc` | `<bq/doc.hpp>` |
| one Format known at compile time | `<bq/format/json.hpp>` (`yaml`, `toml`, `xml`, `bqd`, `bqz`, `cbor`, `msgpack`, `ubjson`, `bson`, `csv`, `ue_ini`) |
| Format chosen at run time: `bq::mux`, Settings | `<bq/format.hpp>` |
| `bq::doc_view` | `<bq/doc_view.hpp>` |
| `bq::mapped_file` | `<bq/mapped_file.hpp>` |
| `bq::thread_pool`, executors | `<bq/executor.hpp>` |

## Address Entries

- Use a Locator literal for a path: `doc.at("server/port"_loc)`, with
  `using namespace bq::literals;`. A plain string literal given to `as<T>` is the **fallback value**,
  not a path: `doc.as<std::string>("port")` returns the root Payload or `"port"`.
- Locator text: `/` separates Keys, `key#1` is the second Entry with that Key, `key#-1` the last,
  `$0` the first child, `key#` any. Escape `~ / $ #` inside a Key as `~0 ~1 ~2 ~3`:
  `"port/~2bq:t"_loc`, `"~1Script~1Engine.Engine"_loc`.
- For Keys from data, compose typed Segments: `bq::single(key) / bq::nth("item"sv, 0)`.
  `bq::single` fails with `ambiguous` when the Key repeats; use `bq::nth` for repeated Keys.
  When the number of Segments is known only at run time, use `bq::dynamic_path<std::string_view>`.
- To add a new Entry, use `bq::append(key)` or `bq::prepend(key)` in `doc[...]` or `put`. Locator
  text has no form for this.
- `at` throws `bq::resolution_error` (`missing`, `ambiguous`, `out_of_range`, and
  `creation_not_allowed` at an `append` or `prepend` in a `bq::dynamic_path`); `find` returns a
  pointer; `doc[path]` creates missing Entries and keeps them if a later step fails.
  See [Paths](reference/api/path.md).

## Read and write values

- Choose the failure policy with the last argument: `as<int>(p)` throws `bq::conversion_error`;
  `as<int>(p, std::nullopt)` returns `std::optional`; `as<int>(p, 4)` returns the fallback;
  `as<bq::bin<T const&>>(p, nullptr)` returns a pointer.
- `put(p, 8080)` writes text `8080`. Store a struct as raw bytes with `put(p, bq::bin(value))`;
  `put(p, value)` for a struct compiles only when you define a Codec for it.
- Arrays: `put(p, std::move(flexarray))` moves the storage (no copy); an lvalue or a span copies.
  Read with `as<std::span<T const>>(p)` (a borrow, needs alignment) or `as<bq::flexarray<T>>(p)`
  (a copy, always works). A borrow from a misaligned Payload fails with `insufficient_alignment`.
- Take an array out without a copy: `as<bq::flexarray_ref<T>>(p).extract()`.
- Your own types: write ADL functions `decode_tree(source, bq::type_tag<T>)` and
  `encode_tree(target, value)` returning `std::expected<…, bq::conversion_failure>`, declared before
  first use. See [Codecs](reference/api/codecs.md).

## Read and write Formats

- Format objects (`bq::json.read`, `bq::bqd.write`) return `std::expected`. `bq::mux` throws
  `bq::format::exception`.
- `bq::mux.read` takes a file as `std::filesystem::path`. A string or `string_view` is content.
  Only a path detects the Format, by extension.
- Output range for a Format object: `std::ranges::subrange(std::back_inserter(buf), std::unreachable_sentinel)`,
  or a stream. A plain container is a fixed-size output and fails with `sink_full`.
  `bq::mux.write(doc, bq::format::id::json)` returns a `std::string`.
- The default Profile (Native) reads JSON `8080` and `"8080"` as the same Payload and writes
  `"8080"`. To keep types when you write a third-party file back, read and write with
  `bq::profile::interop`; types are in child Entries `$bq:t`. Interop Documents of one Format do
  not always write in another Format's Interop Profile. See [Profiles](reference/formats/profiles.md).
- Readers have default limits (`max_depth` 32 or 64, `max_entries` 16 Ki to 4 Mi, bqz `max_size`
  4 GiB). For large trusted input, raise them in the read options or Settings.
- XML: attributes are under `@` (`"server/@/id"_loc`), element text is the Payload. CSV with a
  header: rows have empty Keys, cells are keyed by column (`"#1/name"_loc`).
  See [XML, CSV and INI](how-to/formats/xml-csv-ini.md).

## Large binary data

- Read without copies: `auto v = bq::bqd.view(bq::mapped_file(path));` then
  `v->as<std::span<T const>>(p)`. Borrows are valid while the view lives. A view is read-only:
  borrow `T const`. To edit, copy: `bq::doc d(*v);`.
- `bq::bqd.read` and `bq::mux.read` build a `bq::doc` and copy every Payload.
- bqz threads are off by default: pass `{.threads = 0}`. With
  `bq::set_default_executor(pool)`, reset it with `bq::set_default_executor(nullptr)` before `main`
  returns.
- `bq::pmr::doc` is faster only with an arena (`std::pmr::monotonic_buffer_resource`).

## Merge

`dest.merge(src)` replaces Payloads and merges Children by Key. Repeated Keys fail when the pairing
is unclear: `[a,b]` + `[c]` gives `ambiguous_destination`, `[a]` + `[c,d]` gives
`repeated_source_key`. Erase the target first to replace a list.
See [Merge Documents](how-to/document/merge-documents.md).

## bqt

- Options bind to the next item: `-f`, `-p`, `-s`, `--from`, `--into`, `-r` go **before** the Source
  they apply to. `bqt --from server app.json -f json`.
- stdin, stdout and `--text` default to bqd: `cat a.json | bqt -f json - -f yaml`.
- A Source whose top level has repeated Keys (a JSON array root) fails with `repeated_source_key`.
- Structure of a large file: `bqt big.bqd --ref 0 -f yaml`.
  See [`bqt`](reference/bqt.md).

## Where to look

| Task | Page |
|---|---|
| an error code or exception | [Errors](reference/api/errors.md) |
| `as`/`put` type rules | [Payload conversion](reference/api/payload_conversion.md) |
| build a Document in one expression | [Tree composition](reference/api/make_tree.md) |
| options of one Format | its page under `reference/formats/` |
| a working program | [`src/examples`](../src/examples/README.md) |

## Pointer for your project

Add this line to the `AGENTS.md` or `CLAUDE.md` of a project that uses Barraquito, with the real
path:

```text
Barraquito (C++ Document library): before writing or debugging code that uses `bq::`, read <path>/doc/agents.md.
```
