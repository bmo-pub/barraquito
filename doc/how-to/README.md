# How-to guides

Each guide solves one task. The guides expect that you know the basics from the
[tutorials](../tutorials/README.md).

## Set up

- [Integrate Barraquito into your build](integrate.md)

## Work with Documents

- [Address Entries with Paths and Locators](document/address-entries.md)
- [Store binary arrays in a Document](document/store-binary-arrays.md)
- [Read a list of values as a typed range](document/typed-ranges.md)
- [Merge Documents: defaults, overrides and patches](document/merge-documents.md)
- [Walk every Entry of a Document](document/walk-a-document.md)
- [Build Documents in a memory arena](document/use-an-arena.md)

## Convert values and types

- [Store your own value type in a Payload](conversion/custom-payload-codec.md)
- [Store a struct as a Sub-document](conversion/struct-codec.md)
- [Convert between `bq::doc`, `bq::pmr::doc` and `bq::doc_view`](conversion/convert-tree-types.md)

## Read and write Formats

- [Read and write a Format](formats/read-write-a-format.md)
- [Choose a Format at run time](formats/choose-format-at-runtime.md)
- [Keep the types of a JSON, YAML or CBOR file](formats/round-trip-interop.md)
- [Work with XML, CSV and Unreal INI files](formats/xml-csv-ini.md)
- [Load large files fast](formats/large-files.md)
- [Use threads for bqz](formats/parallel-compression.md)

## Measure speed

- [Run the benchmark](benchmark/run-the-benchmark.md)
- [Compare two benchmark runs](benchmark/compare-two-runs.md)

## Use the bqt tool

- [Convert and merge files with bqt](bqt/convert-files.md)
- [Select, edit and extract with bqt](bqt/select-and-edit.md)
- [Inspect and edit large files with Payload References](bqt/dereference-payloads.md)
