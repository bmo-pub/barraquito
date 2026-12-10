# `bqt`

`bqt [OPTION]... [[ENDPOINT-OPTION]... SOURCE | --erase PATH]... [[ENDPOINT-OPTION]... [-o FILE]]`

A command-line tool that reads Documents from Sources, merges them into one output Document and
writes that Document to one Sink, in any Format of the Registry (ADRs 0001 and 0027).

```sh
bqt a.json -o a.yaml           # transcode a file
bqt < a.bqd -f json            # bqd on stdin, JSON on stdout
bqt -i -odd-name.json          # a Source file whose name starts with '-'
bqt -f json - -o a.bqd         # JSON on stdin, bqd file
bqt a.json b.yaml c.toml -o all.bqd           # merge A, B and C
bqt --from net/servers a.json -f json         # take one tree of a Source
bqt base.json --into cfg over.json -o out.json   # merge a Source at a Path
bqt base.json --into cfg -r over.json -o base.json   # replace a subtree in place
bqt a.json --erase net/old -o a.json          # remove a subtree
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
     output merged so far.
   - An **erase step** (`-e, --erase PATH`) erases the tree at `PATH` in the output. A `PATH`
     with no match is a no-op; a `PATH` with more than one match fails.
3. The output is written to the Sink.

Paths are Locator text ([path.md](path.md)), taken as written. An omitted Path is the root.

The Merge ([tree.md](tree.md)) replaces Payloads and combines Children by key, so a later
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
| Step | `-e, --erase PATH` | erase the tree at `PATH` in the output |
| Sink | `-o, --output FILE` | the Sink file; `-` or omitted: stdout; at most once |
| per endpoint | `-f, --format NAME` | Format name (`json`) or extension (`yml`, `bqdoc`) |
| per endpoint | `-p, --profile NAME` | a Profile of the Format; default: its Native Profile, else its first Profile |
| per endpoint | `-s, --settings TEXT` | inline Settings in bqd; repeatable |
| per endpoint | `--payload` | Source: the bytes become a Payload; Sink: write the Payload bytes |
| per Source | `--from PATH` | the tree to take from the Source; default: its root |
| per Source | `--into PATH` | where to merge the tree in the output; default: the root |
| per Source | `-r, --replace` | erase the tree at `--into` before the merge |
| global | `-S, --settings-file FILE` | common Settings of all endpoints; at most once |
| global | `-h, --help` | usage on stdout, exit code 0, also when the line has other errors |

Binding rules (ADR 0027):

- Per-endpoint and per-Source options apply to the next Source, or to the Sink when `-o` follows.
  Then they reset, so they never carry over to a later endpoint.
- Options after the last Source with no `-o` apply to the stdout Sink.
- `--from`, `--into` or `--replace` in front of the Sink is an error. Options after `-o` are an
  error.
- `--erase` takes its Path as its own value. Options still pending when `--erase` appears are an
  error.
- `--from` on a `--payload` Source is an error.
- `-S` is global: it applies to every endpoint and can appear anywhere, also after `-o`. A
  second `-S` is an error.
- `-` is a Source at most once. `-` as a Source and `-o -` together are permitted.
- A binding error is a usage error: exit code 2.

## Formats

The Format of an endpoint is:

1. the `-f` value: a registered Format name, else a registered extension;
2. else the Format of the file extension (ADR 0026);
3. else bqd. This also holds for stdin, stdout and `--text`.

An unknown `-f` value fails, and the message lists the registered Format names.

## Profiles and Settings

`-p NAME` selects a Profile of the endpoint's Format, for example `-p interop` for JSON or YAML.
The default is the first Profile of the Format: its Native Profile, or `interop` for a Format
that has no Native Profile (csv, ue_ini). A Profile that the Format does not have fails, and the
message lists the Profiles of the Format.

Settings configure the Formats (ADR 0026). The top-level Key is the Format name, for example
`{bqd{max_depth~256}}`; the Format of an endpoint uses only the Settings under its own name. The
Settings of an endpoint are layered:

1. the `-S` file, if given (its Format comes from its extension, else bqd);
2. each `-s` Document of the endpoint, merged over it in command-line order, so a later value
   wins.

`-s` text is always bqd (the text-editable subset, [bqd.md](bqd.md)). The `-s` Documents of one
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
Nth step or `sink`, and `<endpoint>` is the file name, `-`, `--text`, or `--erase PATH`. Read,
Locator syntax, Resolution, Merge, Profile and Settings errors of a Source all name its step. A
`-S` file error has `settings file` in place of `<step>`.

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

The binary is `bin/<config>/tool/bqt`. The tool and its tests link Boost.ProgramOptions, which SCons
compiles from the Boost sources into `bin/<config>/lib/boost_program_options` (see
[dep/README.md](../dep/README.md)). The library never includes or links it.
