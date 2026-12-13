# Select, edit and extract with bqt

Use this guide to take part of a Document, change values, move sub-trees, and move raw bytes in
and out of Payloads, from the command line.

The Paths in these commands are Locator text: `server/port`, `plugins#1`, `a~1b` for the Key
`a/b`. See [Paths](../../reference/api/path.md).

## Take a sub-tree

Put `--from` before the input file:

```sh
bqt --from server app.json -f json
```

```json
{"host":"localhost","port":"8080"}
```

`--from` must match exactly one tree. No match fails with `missing`, more than one with `ambiguous`.

## Set a value

Merge a text input at the Path of the value. `--payload` makes the text a Payload:

```sh
bqt app.json --into server/port --payload -t 9000 -o app.json
```

The output may be the same file as an input. `bqt` reads all inputs before it writes.

To replace a whole sub-tree, add `-r` and give the new tree as bqd text:

```sh
bqt app.json --into server -r -t '{host~example.org}' -f json
```

## Erase, copy and move

These steps work on the result built so far. Put them after the inputs:

```sh
bqt app.json --from plugins --erase -o app.json
bqt app.json --from server --into backup --copy -o app.json
bqt app.json --from server --into net/server --move -o app.json
```

- `--copy` copies the Payloads. `--move` copies no Payload, and the Entry goes to the end of its
  new parent.
- `-r` before `--copy` or `--move` erases the target first.
- `bqt` has no text for "add a new array element". Use the C++ API (`bq::append`) for that.

## Put a file into a Payload

```sh
bqt app.json --into icon --payload icon.png -o app.bqd
```

Use bqd or bqz for the output. Text Formats write binary Payloads as base64.

## Extract a Payload to a file

```sh
bqt --from Topology/Faces/Indices terrain.bqd --payload -o indices.bin
```

`--payload` on the output writes the bytes of the root Payload. `--from` brings the Payload you
want to the root.

## Related

- [Convert and merge files with bqt](convert-files.md)
- [Inspect and edit large files with Payload References](dereference-payloads.md)
- [`bqt` reference](../../reference/bqt.md)
