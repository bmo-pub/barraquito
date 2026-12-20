# `bqt`

`bqt [OPTION]... [[ENDPOINT-OPTION]... SOURCE | [STEP-OPTION]... STEP]... [[ENDPOINT-OPTION]... [-o FILE]]`

A command-line tool that reads Documents from Sources, merges them into one output Document and
writes that Document to one Sink, in any Format of the Registry.

```sh
bqt a.json -o a.yaml           # transcode a file
bqt < a.bqd -f json            # bqd on stdin, JSON on stdout
bqt -i -odd-name.json          # a Source file whose name starts with '-'
bqt -f json - -o a.bqd         # JSON on stdin, bqd file
bqt a.json b.yaml c.toml -o all.bqd           # merge A, B and C
bqt --from net/servers a.json -f json         # take one tree of a Source
bqt base.json --into cfg over.json -o out.json   # merge a Source at a Path
bqt base.json --into cfg -r over.json -o base.json   # replace a subtree in place
bqt a.json --from net/old --erase -o a.json   # remove a subtree
bqt - --from net --into backup/net --copy     # copy a subtree of stdin, no second read
bqt a.json --from net --into old/net --move -o a.json   # move a subtree, no Payload copy
bqt big.bqd --ref 0 -f yaml                   # inspect: Keys, nesting and Payload sizes
bqt big.bqd --deref edited.json -o out.bqd    # put back the Payloads that --ref replaced
bqt -t '{a~1}' -f json                        # a Source given as bqd text
bqt in.json --into net/port --payload -t 8080 -f json -o out.json   # set a value
bqt --into icon --payload icon.png a.json -o a.bqd   # attach a file as a Payload
bqt --from icon a.bqd --payload -o icon.png   # extract a Payload to a file
bqt -f json -p interop -t '{"a":1}'           # read JSON with the Interop Profile
bqt -S limits.json -s '{bqd{max_depth~256}}' big.bqd -f json   # lift a reader limit
```

## Pipeline

1. The output starts as an empty Document.
2. The steps run in command-line order:
   - A **Source step** reads the Source, takes the tree at its `--from` Path and merges it into
     the output at its `--into` Path. The `--into` Path is created when it is missing. With
     `-r, --replace`, the step first erases the tree at `--into`; at the root, it clears the
     output merged so far. With `--deref`, the step first dereferences the Payload References
     of the tree against the output (see below), and `-r` is implied.
   - A **step on the output** works on the output built so far. It takes its Paths from
     `--from`, `--into` and `-r`, as a Source step does.
     - `--from X --erase` erases the tree at `X`. An `X` with no match is a no-op; an `X` with
       more than one match fails. Without `--from`, it clears the output.
     - `--from X --into Y [-r] --copy` takes a copy of the tree at `X`, then merges it at `Y` as a
       Source step does: `Y` is created when it is missing, and `-r` first erases the tree at
       `Y`. The copy is taken before `Y` is resolved, so `X` and `Y` can be inside each other.
       Without `--from`, the copy is the whole output. An `X` with no match or more than one
       match fails, and so does a `Y` with more than one match.
     - `--from X --into Y [-r] --move` takes the tree at `X` out of the output and erases `X`.
       Then `-r` erases the tree at `Y`, and the tree is merged at `Y` as a Source step does. No
       Payload is copied. A moved Entry goes to the end of its new parent. Without `--from`, the
       whole output moves to `Y` (it wraps the output); without `--from` and `--into`, the step
       does nothing. An `X` with no match or more than one match fails, and so does a `Y` with
       more than one match or a `Y` inside `X`. `Y` equal to `X` is permitted: `X` is erased
       before `Y` is resolved, so the Entry goes to the end of its parent. `X` inside `Y` is
       permitted.
     - `--from X --ref N` replaces each Payload under `X` (also at `X`) that is larger than `N`
       bytes with a Payload Reference (see below). Without `--from`, every Payload of the output
       counts. An `X` with no match or more than one match fails.
3. The output is written to the Sink.

Paths are Locator text ([Paths](api/path.md)), taken as written. An omitted Path is the root.

The top level of each Source tree merges Entry by Entry, so it must not have repeated Keys. A
Source whose root is a JSON array (`["a","b"]`), or a tree at `--from` with repeated child Keys,
fails with `bq::merge_error: repeated_source_key`, also with `--into`. Repeated Keys deeper in the
tree are kept.

The Merge ([`bq::tree`](api/tree.md)) replaces Payloads and combines Children by key, so a later
Source's Payloads win and Entries that only the output has are kept. A `--from` Path that has no
match or more than one match fails.

All Sources are read and the output is encoded before the Sink is opened. When a step fails,
nothing is written. A file Sink is overwritten directly, with no temp file and no rename, so a
Sink that is also a Source is permitted (`bqt a.json -o a.json`). A write that fails partway can
leave a file Sink truncated.

## Options

| Kind | Option | Meaning |
|---|---|---|
| Source | `FILE` (positional) | a file |
| Source | `-` (positional), or no Source | stdin |
| Source | `-i, --input FILE` | a file, also for names that start with `-` |
| Source | `-t, --text TEXT` | inline Document text |
| Step | `-e, --erase` | erase the tree at `--from` in the output; without `--from`: clear the output |
| Step | `--copy` | merge a copy of the tree at `--from` of the output at `--into`; without `--from`: a copy of the whole output |
| Step | `--move` | take the tree at `--from` out of the output and merge it at `--into`; without `--from`: the whole output |
| Step | `--ref N` | replace each Payload under `--from` of the output that is larger than `N` bytes with a Payload Reference |
| Sink | `-o, --output FILE` | the Sink file; `-` or omitted: stdout; at most once |
| per endpoint | `-f, --format NAME` | Format name (`json`) or extension (`yml`, `bqdoc`) |
| per endpoint | `-p, --profile NAME` | a Profile of the Format; default: its Native Profile, else its first Profile |
| per endpoint | `-s, --settings TEXT` | inline Settings in bqd; repeatable |
| per endpoint | `--payload` | Source: the bytes become a Payload; Sink: write the Payload bytes |
| per Source | `--deref` | replace each Payload Reference of the Source with the Payload it names in the output; implies `-r` |
| per Source or step | `--from PATH` | the tree to take from the Source, or the tree of the output the step works on; default: the root |
| per Source or step | `--into PATH` | where to merge the tree in the output; default: the root |
| per Source or step | `-r, --replace` | erase the tree at `--into` before the merge |
| global | `-S, --settings-file FILE` | common Settings of all endpoints; at most once |
| global | `-h, --help` | usage on stdout, exit code 0, also when the line has other errors |

Binding rules:

- Per-endpoint options apply to the next Source, or to the Sink when `-o` follows. `--from`,
  `--into` and `-r` apply to the next Source or step on the output. Then they all reset, so they
  never carry over to a later Source, step or Sink.
- Options after the last Source with no `-o` apply to the stdout Sink.
- `--from`, `--into` or `--replace` in front of the Sink is an error. Options after `-o` are an
  error.
- Per-endpoint options (`-f`, `-p`, `-s`, `--payload`) in front of a step on the output are an
  error. `--into` or `-r` in front of `--erase` or `--ref` is an error.
- `--erase`, `--copy` and `--move` take no value: a word after them is a Source. `--ref` takes
  one value `N`, a plain non-negative integer of bytes with no sign and no suffix; another value
  is an error.
- `--from` or `--deref` on a `--payload` Source is an error. `--deref` in front of the Sink or
  a step on the output is an error.
- `-S` is global: it applies to every endpoint and can appear anywhere, also after `-o`. A
  second `-S` is an error.
- `-` is a Source at most once. `-` as a Source and `-o -` together are permitted.
- A binding error is a usage error: exit code 2.

## Formats

The Format of an endpoint is:

1. the `-f` value: a registered Format name, else a registered extension;
2. else the Format of the file extension;
3. else bqd. This also holds for stdin, stdout and `--text`.

An unknown `-f` value fails, and the message lists the registered Format names.

## Profiles and Settings

`-p NAME` selects a Profile of the endpoint's Format, for example `-p interop` for JSON or YAML.
The default is the first Profile of the Format: its Native Profile, or `interop` for a Format
that has no Native Profile (csv, ue_ini). A Profile that the Format does not have fails, and the
message lists the Profiles of the Format.

Settings configure the Formats. The top-level Key is the Format name, for example
`{bqd{max_depth~256}}`; the Format of an endpoint uses only the Settings under its own name. The
Settings of an endpoint are layered:

1. the `-S` file, if given (its Format comes from its extension, else bqd);
2. each `-s` Document of the endpoint, merged over it in command-line order, so a later value
   wins.

`-s` text is always bqd (the text-editable subset, [bqd](formats/bqd.md)). The `-s` Documents of one
endpoint do not change the Settings of another endpoint. There is no common Profile and no
common inline Settings.

Reader limits are Settings. A Source over a limit fails by default; lift the limit with `-s` or
`-S`:

```sh
bqt -S limits.json -s '{bqd{max_depth~256}}' big.bqd -f json
```

Invalid Settings fail with the endpoint named: `-s` text that does not read
(`bqt: step 1 (a.bqd): settings '{bqd': ...`), and a key or value that the Format rejects. A `-S`
file that does not read fails as `bqt: settings file (<file>): <message>`.

## Payload References

A **Payload Reference** is Payload text that stands for a Payload of the output:
`$ref#<size>@<Locator>`, for example `$ref#1048576@meshes/body/vertices`. The root's Payload
becomes `$ref#<size>`, with no `@`.

- `<size>` is the size of the replaced Payload in decimal bytes.
- `<Locator>` is Locator text ([Paths](api/path.md)) from the output root at the time of the
  `--ref` step, also when `--from` scopes the step. Each component is the bare Key when the Key
  is unique among its siblings, else `key#i` (`to_locator(true)`, [Traversal](api/traversal.md)).
  Empty Keys follow the same rule: `$ref#5@` names the only child with an empty Key; `a//b` and
  `a/#1` are other examples.
- Every Payload counts: Attribute Payloads and Container Descriptors of Interop Documents too, so
  a low `N` followed by an Interop Sink can fail in the writer. Choose `N` to keep what the next
  tool needs. A Payload that is already a Payload Reference is replaced as any other Payload.
- `--ref 0` replaces every non-empty Payload. Empty Payloads are kept.
- A Payload Reference is Document content, not a Marker and not an Annotation, so it passes
  through Native and Interop text as written.

To inspect a large Document, write its Keys, nesting and Payload sizes with no Payload bytes:

```sh
bqt big.bqd --ref 0 -f yaml
```

### `--deref`

`--deref` applies to the next Source. The output built so far is the store. The step:

1. reads the Source and takes the tree at its `--from`;
2. replaces each Payload that is a Payload Reference with a copy of the store Payload that it
   names;
3. erases the tree at `--into` (`-r` is implied, and permitted);
4. merges the tree at `--into`.

- A Payload is a Payload Reference when it starts with `$ref#`, followed by one or more decimal
  digits up to the end or up to `@`. Other Payloads are kept as they are.
- One level only: a store Payload that is itself a Payload Reference is copied as it is.
- The step fails when a Locator has a syntax error, when it does not resolve to exactly one
  tree of the store, or when the size differs from the size of the store Payload (also a size
  too large for the platform):
  `bqt: step 2 (-): Payload Reference '$ref#3@a': ...`.

The store must be the output exactly as it was before `--ref`. Rebuild it from the same Sources:

```sh
bqt big.bqd --ref 4096 -f json -p interop \
  | jq '...' \
  | bqt big.bqd --deref -f json -p interop - -o out.bqd
```

Because the Source replaces the output, Entries that jq deleted do not come back. Entries that jq
moved or copied get the Payload that their Payload Reference names.

## Payload mode

With `--payload`, an endpoint moves raw bytes instead of Document text:

- A `--payload` Source (a file, stdin or `--text`) is a Document whose Payload is the bytes and
  which has no Children. Its Format is not used. `--from` on it is an error, because the only
  tree it has is its root.
- A `--payload` Sink writes the Payload bytes of the output root and ignores its Children. Use
  `--from` on the Source to bring the Payload you want to the root.

To set a value, merge a `--payload` text Source at the Path of the value:

```sh
bqt in.json --into net/port --payload -t 8080 -f json -o out.json
```

The Merge replaces the Payload at `net/port` and keeps the other Entries of `in.json`.

## Errors

Errors go to stderr as `bqt: <step> (<endpoint>): <message>`, where `<step>` is `step N` for the
Nth step or `sink`, and `<endpoint>` is the file name, `-`, `--text`, or the flag of a step on the
output (`bqt: step 2 (--erase): ...`). Read, Locator syntax, Resolution, Merge, Profile and
Settings errors of a Source all name its step. A `-S` file error has `settings file` in place of
`<step>`.

| Exit code | Meaning |
|---|---|
| 0 | success, or `--help` |
| 1 | a step failed |
| 2 | a usage error (a wrong command line), unless `-h` is on the line |

## Build

```sh
cd build
scons toolchain=gcc variant=release bqt
```

The binary is `bin/<build_name>/tool/bqt`. See [Build reference](build.md).
