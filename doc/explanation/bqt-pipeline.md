# The bqt pipeline

This page explains why `bqt` is one pipeline with ordered steps, and not a set of subcommands.

## One operation

Converting, merging, selecting, editing and extracting look like different tasks. In `bqt` they
are all one operation:

1. Start with an empty output Document.
2. Run the steps in command-line order. A step reads a Source and merges it into the output, or
   changes the output (`--erase`, `--copy`, `--move`, `--ref`).
3. Write the output.

Each task is a special case:

| Task | Command |
|---|---|
| convert | `bqt a.json -o a.yaml` (one Source, one Sink) |
| merge | `bqt base.json user.yaml -o out.json` (several Sources) |
| select | `bqt --from net a.json` (`--from` on a Source) |
| set a value | `bqt a.json --into net/port --payload -t 80` |
| extract bytes | `bqt --from icon a.bqd --payload -o icon.png` |

Subcommands (`convert`, `get`, `merge`) would need three vocabularies for one operation, and would
have no natural place for several Sources.

## Options bind to the next item

Options such as `-f`, `-p` and `-s` apply to the next Source, or to the Sink when `-o` follows, as
in ffmpeg. `--from`, `--into` and `-r` apply to the next step. After use, they reset. So each file
on a command line can have its own Format and Profile, and no option leaks to a later item.

## Merge, not replace

A later Source merges into the output by default. Replacing by default would make `bqt a b c` keep
only `c`, and the main use, layered configuration, would need a flag on every Source. `-r` asks for
a replace where you want it.

## Steps on the output

`--copy` and `--move` work on the output built so far, not on a Source. A Source can be stdin or
`--text`, which cannot be read twice. `--move` copies no Payload; this matters for large arrays.

## Payload References

To edit the metadata of a large file with a text tool, `--ref N` replaces large Payloads with text
such as `$ref#786432@Streams/Vertices/Positions`. `--deref` puts them back from the original file.

- A Reference names a Locator, not a content hash. It needs no hashing and is readable. The cost:
  the original must be the same at `--deref` time as at `--ref` time.
- The original file is the store, so a pipeline needs no temporary file.
- `--deref` replaces the output with the edited Document. Entries that the text tool deleted stay
  deleted.

## Safe writes

`bqt` reads all Sources and encodes the output before it opens the Sink. When any step fails, it
writes nothing. So `bqt a.json ... -o a.json` is safe. A write that fails part way (a full disk)
can still leave the file truncated.

## Related

- [`bqt` reference](../reference/bqt.md)
- [Tutorial 4: Inspect and edit Documents with `bqt`](../tutorials/04-inspect-with-bqt.md)
- [How to convert and merge files with bqt](../how-to/bqt/convert-files.md)
