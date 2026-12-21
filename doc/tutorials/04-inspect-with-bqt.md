# Tutorial 4: Inspect and edit Documents with `bqt`

In this tutorial, you use the command-line tool `bqt` on the files of the earlier tutorials. You
look at the structure of a binary mesh file, take out its metadata, extract an array, change a
value, and edit the file with a text editor.

You will learn:

- how `bqt` reads Sources, merges them, and writes one Sink;
- how to select a part of a Document with `--from` and `--into`;
- how to see the structure of a large file with `--ref`;
- how to edit the text parts of a binary file and keep its arrays with `--deref`.

## Before you start

Complete [Tutorial 2](02-mesh-document.md). The directory `~/bq-tutorial` must hold `terrain.bqd`,
`terrain.bqz`, `app.json` and `override.yaml`.

Build `bqt` and put it on your `PATH`:

```sh
cd $BQ_ROOT/build
scons toolchain=gcc variant=release bqt
export PATH=$BQ_ROOT/bin/gcc-release/tool:$PATH
cd ~/bq-tutorial
```

## Step 1: Convert a file

Merge the two configuration files of Tutorial 1 into one YAML file:

```sh
bqt app.json override.yaml -o merged.yaml
cat merged.yaml
```

The output is:

```yaml
name: viewer
server:
  host: localhost
  port: "9090"
plugins:
  - mesh
  - image
log:
  level: debug
```

This is the same Merge as `config.merge(...)` in Tutorial 1. `bqt` starts with an empty Document,
merges each **Source** into it in order, and writes the result to the **Sink** (`-o`). The Format
of each file comes from its extension. With one Source, `bqt` only converts:
`bqt app.json -o app.yaml`.

## Step 2: See the structure of a large file

`terrain.bqd` is binary. Print it as YAML, but replace each Payload with its size:

```sh
bqt terrain.bqd --ref 0 -f yaml
```

The output is:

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

- `--ref 0` is a step on the output. It replaces each Payload larger than 0 bytes with a
  **Payload Reference**: `$ref#<size>@<Locator>`.
- `-f yaml` selects the Format of the Sink. Without `-o`, the Sink is the standard output.

You can now see the full data model without megabytes of base64.

## Step 3: Take out the metadata

Write only the `Properties` Sub-document, as indented JSON:

```sh
bqt --from Properties terrain.bqz -f json -s '{json{indent~2}}'
```

The output is:

```json
{
  "Title": "terrain 256x256",
  "Material": "grass",
  "Metrical": {
    "Aabb": {
      "$b64": "AAAAAAAAAABc/3+/AAB/QwAAf0NI/X8/"
    }
  }
}
```

- `--from Properties` applies to the next Source: `bqt` takes only that Sub-document. The value
  is a Locator, the same syntax as `"Properties"_loc` in C++.
- `-s` gives **Settings** to the Sink: here, the JSON option `indent`. The Settings text is in the
  bqd text form: `{json{indent~2}}` is a Document with the Entry `json`, which has the Entry
  `indent` with the Payload `2`.
- The input is the compressed file. `bqt` reads bqz the same way as bqd.

Another way is to remove the large parts. `--erase` is a step on the output:

```sh
bqt terrain.bqd --from Streams --erase --from Topology --erase -o metadata.yaml
cat metadata.yaml
```

```yaml
Properties:
  Title: terrain 256x256
  Material: grass
  Metrical:
    Aabb: !!binary AAAAAAAAAABc/3+/AAB/QwAAf0NI/X8/
```

YAML has a binary type, so the bounding box is `!!binary`.

## Step 4: Extract an array to a file

Write the raw bytes of the positions to a file:

```sh
bqt --from Streams/Vertices/Positions terrain.bqd --payload -o positions.bin
ls -l positions.bin
```

The file has 786432 bytes: 65536 vertices × 3 floats × 4 bytes. `--payload` on the Sink writes the
Payload of the output root, with no Format. Any program can read the file as an array of floats.

`--payload` on a Source does the opposite: it makes a file's bytes a Payload. For example,
`bqt terrain.bqd --into Textures/Grass --payload grass.png -o terrain.bqd` adds an image to the
mesh.

## Step 5: Change one value

Set the material to `snow` and write a new compressed file:

```sh
bqt terrain.bqd --into Properties/Material --payload -t snow -o snowy.bqz
bqt --from Properties snowy.bqz -f yaml
```

```yaml
Title: terrain 256x256
Material: snow
Metrical:
  Aabb: !!binary AAAAAAAAAABc/3+/AAB/QwAAf0NI/X8/
```

- `-t snow` is a Source given as text on the command line. With `--payload`, the text is the
  Payload of the Source.
- `--into Properties/Material` merges the Source at that Locator. The Merge replaces the Payload
  there and keeps everything else.

## Step 6: Edit a binary file in a text editor

Print the mesh as JSON, but replace only the Payloads that are larger than 64 bytes:

```sh
bqt terrain.bqd --ref 64 -f json -s '{json{indent~2}}' > terrain.json
```

`terrain.json` holds the metadata as plain text and a Payload Reference for each array. Open it in
a text editor and change `"grass"` to `"sand"`. Or use `sed`:

```sh
sed -i 's/"grass"/"sand"/' terrain.json
```

Now put the arrays back:

```sh
bqt terrain.bqd --deref terrain.json -o sandy.bqz
bqt --from Properties/Material sandy.bqz -f json
```

The output is `"sand"`. What happened:

1. The first Source, `terrain.bqd`, builds the output. It holds the original arrays.
2. `--deref` applies to the next Source, `terrain.json`. Each Payload Reference in it is replaced
   with the Payload that it names in the output. Then the Source replaces the output.

Only the arrays come from `terrain.bqd`. Everything that you changed in the text comes from
`terrain.json`. The same pipeline works with `jq` and other text tools.

## Step 7: See an error

Ask for a Sub-document that does not exist:

```sh
bqt --from Nope terrain.bqd
echo $?
```

```text
bqt: step 1 (terrain.bqd): bq::resolution_error: missing at depth 0
1
```

The message names the step and the Source. When a step fails, `bqt` writes nothing.

## What you learned

- `bqt` runs one pipeline: Sources and steps in command-line order, merged into one output, written
  to one Sink.
- `--from` selects what a Source gives; `--into` selects where it goes.
- `--ref N` shows the structure of a large file; `--deref` puts the large Payloads back after a
  text edit.
- `--payload` moves raw bytes in and out of a Document.
- `-f`, `-p` and `-s` select the Format, the Profile and the Settings of each file.

## Next steps

- [Convert and merge files with `bqt`](../how-to/bqt/convert-files.md),
  [Select, copy, move and erase with `bqt`](../how-to/bqt/select-and-edit.md) and
  [Edit large Documents as text with `bqt`](../how-to/bqt/dereference-payloads.md) solve more tasks.
- [`bqt`](../reference/bqt.md) lists every option and the binding rules.
