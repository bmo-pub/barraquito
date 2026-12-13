# Inspect and edit large files with Payload References

Use this guide to look at the structure of a large bqd or bqz file, and to edit its metadata with a
text tool such as `jq`, without copying the large Payloads into text. The example is `terrain.bqd`
from `src/examples` (`mesh_write`).

A **Payload Reference** is text that stands for a Payload: `$ref#<size>@<Locator>`, for example
`$ref#786432@Streams/Vertices/Positions`.

## See the structure

`--ref N` replaces each Payload larger than `N` bytes with a Payload Reference:

```sh
bqt terrain.bqd --ref 0 -f yaml
```

```yaml
Streams:
  Vertices:
    Positions: "$ref#786432@Streams/Vertices/Positions"
    Normals: "$ref#786432@Streams/Vertices/Normals"
Topology:
  Faces:
    Indices: "$ref#1560600@Topology/Faces/Indices"
Properties:
  Title: "$ref#15@Properties/Title"
  Material: "$ref#5@Properties/Material"
  Metrical:
    Aabb: "$ref#24@Properties/Metrical/Aabb"
```

`--ref 0` replaces every Payload that is not empty, so you see Keys, nesting and sizes.
To limit the step to one sub-tree, put `--from` before `--ref`: `--from Streams --ref 0`.

## Edit the metadata

1. Write the file as text, with only the large Payloads replaced:

   ```sh
   bqt terrain.bqd --ref 64 -f json > edit.json
   ```

2. Edit `edit.json` with any tool:

   ```sh
   jq '.Properties.Material = "rock"' edit.json > edited.json
   ```

3. Put the Payloads back. Read the original file first, then the edited file with `--deref`:

   ```sh
   bqt terrain.bqd --deref -f json edited.json -o terrain.bqd
   ```

`--deref` replaces each Payload Reference with a copy of the Payload that it names in the original
file. Then the edited Document replaces the output, so Entries that you deleted stay deleted.

You can do it in one pipeline:

```sh
bqt terrain.bqd --ref 64 -f json \
  | jq '.Properties.Material = "rock"' \
  | bqt terrain.bqd --deref -f json - -o terrain.bqd
```

## Choose N

- Keep the Payloads that you want to edit: they must be smaller than or equal to `N`.
- With an Interop output, Annotation Payloads count too. A low `N` can make the writer fail.
  Use `N` of 64 or more.

## Check

- The original file must not change between `--ref` and `--deref`.
- `--deref` fails when a Reference names no Entry, or when the size differs:

  ```text
  bqt: step 2 (bad.json): Payload Reference '$ref#7@Streams/Vertices/Positions': the store Payload has 786432 bytes
  ```

- You can move or copy a Reference to another place. That place gets the Payload it names.

## Related

- [`bqt`: Payload References](../../reference/bqt.md#payload-references)
- [Tutorial 4: Inspect and edit Documents with `bqt`](../../tutorials/04-inspect-with-bqt.md)
