# Reference

Technical descriptions of the Barraquito API, the Formats and the tools. Use these pages to look
up the exact behavior of a type, a function or an option.

## Documents and Trees

| Page | Header | Content |
|---|---|---|
| [`bq::doc`](api/doc.md) | `<bq/doc.hpp>` | the Document, `bq::pmr::doc`, Interop Documents |
| [`bq::assoc_tree`](api/assoc_tree.md) | `<bq/doc.hpp>` | Associative Trees and Forests |
| [`bq::tree`](api/tree.md) | `<bq/tree.hpp>` | the generic Tree, Children, Merge, conversion between Tree types |
| [Tree composition](api/make_tree.md) | `<bq/make_tree.hpp>` | the call operator, `bq::make_tree`, `bq::make_doc` |
| [Paths](api/path.md) | `<bq/path.hpp>` | Segments, Paths, Locators, `at`, `find`, `[]`, `erase` |
| [Payload conversion](api/payload_conversion.md) | `<bq/codec/*.hpp>` | `as<T>()` and `put()`, built-in numeric, text and binary Codecs |
| [Codecs](api/codecs.md) | `<bq/codec.hpp>` | the Codec contract, pairs and tuples, structural Codecs |
| [Traversal](api/traversal.md) | `<bq/traversal.hpp>` | depth-first walks |
| [`bq::views`](api/views.md) | `<bq/views.hpp>` | range adaptors over Trees |
| [Document View](api/doc_view.md) | `<bq/doc_view.hpp>` | `bq::doc_view`, the read-only zero-copy Document |
| [`bq::noop`](api/functional.md) | `<bq/functional.hpp>` | the no-op callback |
| [Errors](api/errors.md) | | an index of exceptions, error types and codes |

## Containers and memory

| Page | Header | Content |
|---|---|---|
| [Flexarray](api/flexarray.md) | `<bq/flexarray.hpp>` | `bq::flexarray`, refs, views, casts |
| [Type-agnostic allocators](api/allocator.md) | `<bq/allocator.hpp>` | `bq::aligned_allocator`, `bq::pmr::aligned_allocator` |
| [`bq::ordered_multimap`](api/ordered_multimap.md) | `<bq/ordered_multimap.hpp>` | Ordered Multimap and Ordered Map |
| [`bq::compact_vector`](api/compact_vector.md) | `<bq/compact_vector.hpp>` | the compact vector |
| [`bq::mapped_file`](api/mapped_file.md) | `<bq/mapped_file.hpp>` | read-only file mapping |
| [Executors](api/executor.md) | `<bq/executor.hpp>` | thread sources for parallel calls |
| [Base Encodings](api/base_encoding.md) | `<bq/base_encoding.hpp>` | base64, hex and custom alphabets |

## Formats

| Page | Content |
|---|---|
| [Formats: common rules](formats/common.md) | Format objects, input and output, errors, limits, common options |
| [Profiles, Markers and Annotations](formats/profiles.md) | Native and Interop Profiles |
| [Multiplexer](formats/mux.md) | `bq::mux`, Settings, the Registry |
| [bqd](formats/bqd.md) | the Barraquito binary Format, wire format |
| [bqz](formats/bqz.md) | compressed bqd |
| [JSON](formats/json.md), [YAML](formats/yaml.md), [TOML](formats/toml.md), [XML](formats/xml.md) | text Formats |
| [CBOR and MessagePack](formats/cbor_msgpack.md), [UBJSON](formats/ubjson.md), [BSON](formats/bson.md) | binary Formats |
| [CSV](formats/csv.md), [Unreal INI](formats/ue_ini.md) | fixed-shape Formats |

## Tools and build

| Page | Content |
|---|---|
| [`bqt`](bqt.md) | the command-line tool |
| [`benchmark`](benchmark.md) | the benchmark program: options, data folders, rows, result file, exit codes |
| [Benchmark results](benchmark-results.md) | the measured results on one machine |
| [Build reference](build.md) | SCons variables, targets, outputs, dependencies, macros |
| [Dependencies](dependencies.md) | third-party packages: sources, licenses, test notes |
| [Glossary](glossary.md) | the terms of the documentation |
