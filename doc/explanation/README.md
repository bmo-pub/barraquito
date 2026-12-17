# Explanation

These pages explain why Barraquito works as it does. Read them to understand the design and its
trade-offs. They contain no steps to follow.

## Start here

- [Why Barraquito](why-barraquito.md): the problem, the design decisions, how a system uses it, when not to use it

## The model

- [The Document model](document-model.md): Keys, untyped Payloads, Sub-documents
- [Binary data from end to end](binary-data-end-to-end.md): how a large array moves with no copies
- [Payloads and alignment](payload-and-alignment.md): Flexarrays, borrows and copies, alignment rules

## The C++ design

- [Tree architecture](tree-architecture.md): `bq::tree`, keyed Children, views, conversions
- [Paths and Locators](paths-and-locators.md): compile-time Paths and run-time text
- [Codecs: how values become Documents](codecs.md): ADL Codecs and failure policies
- [Memory and performance](memory-and-performance.md): small containers, arenas, views
- [Benchmarks](benchmarks.md): speed next to Boost.JSON, RapidJSON, nlohmann/json, msgpack-cxx and pugixml, and on real 3D asset data

## Formats and tools

- [How Formats are designed](formats.md): Format objects, the Multiplexer, errors, limits
- [Profiles: Native and Interop](profiles.md): Markers, Annotations, which Profile to use
- [The bqd and bqz Formats](bqd-and-bqz.md): the binary layout, compression, threads
- [The bqt pipeline](bqt-pipeline.md): one operation for convert, merge, select and edit
