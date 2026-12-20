# Convert and merge files with bqt

Use this guide to change the Format of a file, or to merge several files into one, from the
command line. The examples use `app.json` and `override.yaml` from `src/examples`.

`bqt` is in `bin/<build_name>/tool/bqt` after `scons bqt`. See [Build reference](../../reference/build.md).

## Convert a file

The file extensions select the Formats:

```sh
bqt app.json -o app.yaml
bqt app.json -o app.bqd
```

Without `-o`, `bqt` writes to stdout. Without `-f`, stdout is bqd, so name the Format:

```sh
bqt app.json -f yaml
```

An option such as `-f` applies to the next file, or to the output when no file follows.

## Read from stdin

stdin is bqd by default too. Put `-f` before `-`:

```sh
cat app.json | bqt -f json - -f yaml
```

## Set Format options

Give Settings as bqd text with `-s`. The top-level Key is the Format name:

```sh
bqt app.json -f json -s '{json{indent~2 final_newline~true}}'
```

For many options, keep them in a file and give it once with `-S settings.json`. It applies to every
input and output. Each Format page in the [Reference](../../reference/README.md) lists its options.

## Merge files

List the files. Each one is merged over the result of the ones before it:

```sh
bqt app.json override.yaml -o merged.json
```

```json
{"name":"viewer","server":{"host":"localhost","port":"9090"},"plugins":["mesh","image"],"log":{"level":"debug"}}
```

- A later file replaces Payloads and adds new Entries. Entries that only the earlier file has stay.
- To merge a file into a sub-tree, put `--into` before it: `bqt app.json --into server net.yaml`.
- To replace a sub-tree instead of merging into it, add `-r`.
- Arrays merge by position only in simple cases. When the merge cannot pair the Entries, it fails.
  See [Merge Documents](../document/merge-documents.md#handle-repeated-keys).

## Keep JSON or YAML types

The Native Profile writes every scalar as text, so `8080` becomes `"8080"`. To keep numbers and
Booleans when you convert inside one Format family, use the Interop Profile at both ends:

```sh
bqt -p interop app.json -p interop -o app.out.json
```

An Interop Document of one Format does not always write in another Format's Interop Profile. See
[Keep the types of a JSON, YAML or CBOR file](../formats/round-trip-interop.md).

## Check

- A file whose root is an array (`["a","b"]`), or that has repeated Keys at the top level, fails
  with `repeated_source_key`. Convert it with the C++ API (`bq::mux`) instead.
- The exit code is 0 on success, 1 when a step fails and 2 for a wrong command line.
- When a step fails, `bqt` writes nothing. The message names the step and the file:
  `bqt: step 1 (a.json): ...`.

## Related

- [Select, edit and extract with bqt](select-and-edit.md)
- [`bqt` reference](../../reference/bqt.md)
