# YAML binary read report

`yaml_bench` (`src/bench/yaml_bench.cpp`) reads one Document with one large binary Payload
(1, 8 and 32 MiB of random bytes) in two Formats:

- YAML: `data: !!binary |` with lines of 76 base64 characters, as `bq::yaml::write` writes it.
- JSON: `{"data":{"$b64":"…"}}`, as `bq::json::write` writes it.

The program makes its own input, so it takes no arguments. It is built only when rapidyaml is
found. Build and result files: [Benchmarks](bench.md).

## Columns

`payload` is the size of the decoded bytes. `yaml bytes` and `json bytes` are the input sizes.
`yaml` and `json` are read rates in MiB of decoded bytes per second (median of 5 samples of at
least 0.3 s each, after one warm-up read). `ratio` is `yaml / json`.

## What the YAML read does

1. Copies the input once (rapidyaml changes its buffer).
2. rapidyaml finds the end of the literal block. For a `!!binary` value the reader turns off
   rapidyaml's scalar filtering, so the indentation stays in the text: it is base64 white space.
   Filtering a large literal block costs more than decoding it.
3. The reader checks the base64 text and gets the decoded size.
4. It decodes the text straight into the Payload, with no buffer in between.

If the unfiltered text is not base64, the reader reads the input again with filtering, so the
value is read as its text. This is rare and is not measured.

The JSON read keeps the base64 text in a Payload first, then does steps 3 and 4 when it fits the
`$b64` Marker.
