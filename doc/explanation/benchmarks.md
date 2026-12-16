# Benchmarks

This page shows how fast Barraquito reads and writes data next to well-known third-party
libraries, and explains how the `benchmark` program measures it. Use it to decide whether
Barraquito fits your speed needs, and which Format and Document type to use.

The benchmark answers these questions:

1. Are bqd and the in-memory Document at least as fast as the fastest libraries for the fastest
   Formats (MessagePack, BSON)?
2. Are they substantially faster than JSON and XML?
3. How much slower and smaller is bqz than bqd? And than compressed JSON or MessagePack?
4. Are Barraquito's readers and writers for third-party Formats not substantially slower than the
   most popular native libraries, on our samples?
5. How much slower are they than the fastest libraries on third-party benchmark data?

The tables come from default runs of the `benchmark` program on one machine: an AMD Ryzen 7
5800H laptop (8 cores, 16 threads), with GCC 14 and Clang 19 on WSL2 and with MSVC 19.44 on
Windows 10, on 2026-12-16 and 2026-12-17 (see [Machines](#machines)). Each run measured the
same 21 inputs: our 7 samples and the 14 Boost.JSON files.

**How much to trust a number.** Two default GCC runs on different days differ by a median of
4% per parser row, and by up to about 11% for 9 of 10 rows. Do not read smaller differences. The
sample rows move more: the time of a large-Payload load depends on the state of the heap and of
the memory mappings that the earlier rows leave, so all ratios of one sample can move together
by up to 3× between runs (see [Fresh memory](#fresh-memory)). Compare the samples by their
means, and run twice before you trust one sample.

The reference is a Barraquito Document in an arena (`bq::pmr::doc` with a
`std::pmr::monotonic_buffer_resource`): the fast libraries build their DOM in an arena too. The
`bq` rows show the default `bq::doc`.

## Summary

- **Real asset data: bqd loads 9–16× faster than JSON** with the fastest JSON parser
  (Boost.JSON), 27–50× faster than RapidJSON, and 11–22× faster than XML with pugixml
  (geometric means over the 7 samples on the three compilers; 5–39× per sample against
  Boost.JSON). A read-only `bq::doc_view` over bqd is ready in 0.14 µs to 0.1 ms, because it
  copies no Payload: its time depends on the number of Entries, not on the bytes.
- **Binary Formats tie on full loads.** MessagePack, CBOR and BSON load in 0.8–1.35× the time of
  bqd (geometric means), with Barraquito's readers and with msgpack-cxx. A full load of these
  samples is mostly the copy of large binary Payloads, and every binary Format copies them once.
  bqd's lead over them is the view, the alignment of the arrays for typed access, and a Document
  that can change.
- **bqz is as small as MessagePack in LZ4, and smaller than JSON in LZ4.** bqz holds the 279 MB
  of bqd in 163 MB. MessagePack in an LZ4 frame of the same level is the same size, JSON in LZ4
  takes 222 MB (bqz is 25–37% smaller per sample), and plain JSON 372 MB. One thread loads
  bqz 5–6× faster than Boost.JSON loads the plain JSON, 6–10× faster than LZ4 plus Boost.JSON,
  and 1.5–1.8× faster than LZ4 plus MessagePack. A bqz save takes 4.6–7.9× a bqd save, and is
  1.4–1.6× faster than a JSON save and 1.6–1.9× faster than an LZ4 MessagePack save.
- **General-purpose parsing is slower than the fastest libraries.** On the Boost.JSON benchmark
  files, a JSON read into the arena Document takes 1.3–1.6× the time of Boost.JSON (0.9–3.8× per
  file), 1.9–2.2× that of Boost.JSON in an arena, and 1.7–2.0× that of RapidJSON, and is
  2.9–3.5× faster than nlohmann/json. msgpack-cxx reads 3–5× faster than `bq::msgpack`, and
  pugixml 9–10× faster than `bq::xml`. Those libraries hold values in fixed-size nodes. A
  Barraquito Document gives each Entry a Key, a Payload and Children, so that every Entry can
  change and be addressed by Path.
- **Use an arena for short-lived Documents.** A read into the default `bq::doc` takes 1.6–1.75×
  the time of the arena read for JSON, 1.6–2.1× for MessagePack, and 1.2× for XML. A load of
  large binary Payloads gains less: on Linux the two tie (1.05×), and on Windows the default
  `bq::doc` loads faster (0.82×, down to 0.58× on `base`), because a new arena maps new memory on
  each load. See [How to build Documents in a memory arena](../how-to/document/use-an-arena.md).

## Parsers

Cells: the time of the row divided by the time of the Barraquito row of the same Format and
file (`bq-arena` for reads, `bq` for writes), in the same round. **Above 1, the Barraquito row
is faster.** Geometric mean over the 14 Boost.JSON files, with the range. See [Rows](#rows) for
what each row does. The MessagePack and XML files are the Boost.JSON files written by
Barraquito's Native writers (see [Data](#data)).

### JSON

Read, relative to `json:bq-arena`:

| Row | GCC 14 | Clang 19 | MSVC 19.44 |
|---|---|---|---|
| bq | 1.73 (1.50–2.34) | 1.75 (1.52–2.27) | 1.58 (1.27–2.08) |
| boost.json | 0.75 (0.46–1.10) | 0.76 (0.43–1.16) | 0.63 (0.26–1.03) |
| boost.json-arena | 0.51 (0.39–0.69) | 0.52 (0.42–0.74) | 0.45 (0.29–0.67) |
| rapidjson | 0.56 (0.39–1.14) | 0.60 (0.37–1.42) | 0.50 (0.23–1.32) |
| nlohmann | 3.47 (2.60–5.63) | 3.18 (2.33–4.47) | 2.95 (1.94–4.74) |

Write, relative to `json:bq`:

| Row | GCC 14 | Clang 19 | MSVC 19.44 |
|---|---|---|---|
| boost.json | 0.46 (0.32–0.93) | 0.52 (0.36–1.03) | 0.53 (0.42–0.81) |
| rapidjson | 0.74 (0.49–1.38) | 0.81 (0.52–1.51) | 0.55 (0.40–1.07) |
| nlohmann | 1.21 (0.87–2.42) | 1.49 (0.99–4.00) | 1.16 (0.72–2.52) |

The Native Profile keeps numbers as text Payloads, so `json:bq` writes them as JSON strings.

### MessagePack

Read, relative to `msgpack:bq-arena`:

| Row | GCC 14 | Clang 19 | MSVC 19.44 |
|---|---|---|---|
| bq | 2.13 (1.80–2.87) | 2.08 (1.78–2.57) | 1.59 (1.21–1.95) |
| msgpack-cxx | 0.26 (0.20–0.31) | 0.31 (0.23–0.36) | 0.20 (0.11–0.27) |

Write, relative to `msgpack:bq`:

| Row | GCC 14 | Clang 19 | MSVC 19.44 |
|---|---|---|---|
| msgpack-cxx | 0.27 (0.10–0.38) | 0.44 (0.23–0.56) | 0.30 (0.22–0.38) |

### XML

Read, relative to `xml:bq-arena`:

| Row | GCC 14 | Clang 19 | MSVC 19.44 |
|---|---|---|---|
| bq | 1.22 (1.10–1.34) | 1.21 (1.07–1.35) | 1.21 (1.12–1.32) |
| pugixml | 0.10 (0.082–0.14) | 0.10 (0.08–0.13) | 0.11 (0.074–0.19) |

Write, relative to `xml:bq`:

| Row | GCC 14 | Clang 19 | MSVC 19.44 |
|---|---|---|---|
| pugixml | 0.20 (0.082–0.32) | 0.21 (0.086–0.36) | 0.15 (0.10–0.28) |

## Real data: 3D asset samples

Each of the 7 samples is a real Document in bqd, and its twins in the other Formats (see
[Data](#data)). A load ends when every binary value is available as contiguous bytes.

Load time relative to `bqd:bq-arena` (above 1: slower than the bqd load), geometric mean over
the samples, with the range:

| Row | GCC 14 | Clang 19 | MSVC 19.44 |
|---|---|---|---|
| bqd:bq-arena | 1.00 (1.00–1.00) | 1.00 (1.00–1.00) | 1.00 (1.00–1.00) |
| bqd:bq | 1.05 (0.98–1.18) | 1.07 (1.00–1.22) | 0.82 (0.58–1.02) |
| bqd:bq-view | 0.0019 (2.9e-05–0.039) | 0.0025 (0.00011–0.039) | 0.0016 (6.9e-05–0.018) |
| bqz:bq/1 | 2.07 (0.45–6.91) | 2.57 (1.67–7.24) | 1.95 (1.20–3.12) |
| bqz:bq-view/1 | 1.99 (0.42–5.77) | 2.49 (1.21–6.12) | 1.86 (1.08–3.32) |
| bqz:bq/8 | 1.30 (0.50–3.44) | 1.62 (1.01–3.65) | 1.41 (1.00–2.24) |
| bqz:bq-view/8 | 0.77 (0.17–2.32) | 0.98 (0.64–2.57) | 0.82 (0.59–1.42) |
| msgpack:bq | 0.87 (0.29–1.28) | 1.18 (0.77–2.23) | 0.88 (0.67–1.09) |
| msgpack:bq-arena | 0.82 (0.29–1.10) | 1.10 (0.76–2.22) | 1.02 (0.92–1.17) |
| msgpack:msgpack-cxx | 0.79 (0.29–1.02) | 1.07 (0.79–2.20) | 0.88 (0.55–1.21) |
| cbor:bq | 0.86 (0.29–1.28) | 1.21 (0.78–2.95) | 0.88 (0.65–1.08) |
| cbor:bq-arena | 0.81 (0.29–1.22) | 1.13 (0.77–2.94) | 1.00 (0.92–1.06) |
| bson:bq | 0.91 (0.40–1.36) | 1.34 (1.03–3.70) | 0.86 (0.64–1.04) |
| bson:bq-arena | 0.85 (0.40–1.07) | 1.26 (0.95–3.69) | 1.05 (0.98–1.21) |
| json:bq | 21.06 (8.83–62.83) | 26.45 (16.78–66.16) | 13.89 (10.06–21.30) |
| json:bq-arena | 21.76 (8.79–64.19) | 27.31 (16.75–66.78) | 14.53 (11.08–23.43) |
| json:boost.json | 13.12 (5.42–36.49) | 16.29 (10.19–38.91) | 9.13 (6.97–13.20) |
| json:boost.json-arena | 13.57 (5.46–36.42) | 17.00 (10.37–38.57) | 9.62 (7.32–16.89) |
| json:rapidjson | 34.22 (15.26–98.41) | 49.98 (31.79–121.82) | 27.02 (19.53–39.88) |
| json:nlohmann | 103.59 (48.46–302.00) | 99.71 (61.72–242.12) | 64.16 (47.71–99.70) |
| xml:bq | 41.02 (17.32–123.34) | 53.59 (32.43–127.94) | 32.73 (24.20–51.88) |
| xml:bq-arena | 41.01 (17.23–122.70) | 53.87 (32.73–126.41) | 33.09 (25.08–52.41) |
| xml:pugixml | 17.76 (7.06–48.37) | 21.52 (12.81–48.34) | 11.33 (8.51–18.09) |
| json+lz4:bq | 25.09 (9.85–73.98) | 34.12 (21.07–78.23) | 16.21 (11.33–26.67) |
| json+lz4:boost.json | 18.44 (6.59–48.85) | 25.53 (14.27–52.15) | 11.67 (8.46–19.20) |
| json+lz4:boost.json-arena | 20.25 (10.10–48.58) | 25.19 (14.28–51.88) | 12.36 (8.96–22.28) |
| json+lz4:rapidjson | 42.24 (23.04–112.78) | 58.54 (34.37–133.75) | 28.49 (20.54–43.55) |
| json+lz4:nlohmann | 109.93 (51.09–318.81) | 110.42 (66.80–255.19) | 67.64 (49.67–104.76) |
| msgpack+lz4:bq | 3.78 (0.99–7.87) | 4.75 (2.93–8.51) | 2.84 (1.87–4.28) |
| msgpack+lz4:msgpack-cxx | 3.67 (0.97–7.78) | 5.47 (2.73–12.14) | 2.76 (1.70–4.18) |

Save time relative to `bqd:bq` (a save from a `bq::doc`):

| Row | GCC 14 | Clang 19 | MSVC 19.44 |
|---|---|---|---|
| bqd:bq | 1.00 (1.00–1.00) | 1.00 (1.00–1.00) | 1.00 (1.00–1.00) |
| bqz:bq/1 | 7.86 (2.26–39.07) | 6.83 (2.41–35.77) | 4.59 (2.06–11.02) |
| bqz:bq/8 | 4.56 (1.30–15.64) | 4.34 (1.42–15.51) | 2.55 (1.81–4.19) |
| msgpack:bq | 3.24 (1.64–6.09) | 3.05 (1.75–6.25) | 3.45 (2.89–4.23) |
| msgpack:msgpack-cxx | 1.13 (0.93–1.43) | 1.05 (0.89–1.37) | 1.55 (0.85–2.21) |
| cbor:bq | 3.23 (1.61–6.17) | 3.04 (1.76–6.29) | 3.28 (2.82–4.23) |
| bson:bq | 3.23 (1.61–6.04) | 3.06 (1.74–6.34) | 3.37 (2.93–3.92) |
| json:bq | 11.21 (3.88–25.62) | 9.44 (4.14–23.37) | 7.43 (6.30–8.98) |
| json:boost.json | 10.60 (3.94–21.19) | 9.04 (4.25–17.73) | 7.15 (4.19–15.26) |
| json:rapidjson | 19.44 (4.00–58.98) | 18.61 (4.38–59.52) | 13.10 (11.77–17.67) |
| json:nlohmann | 38.26 (8.60–109.07) | 40.12 (10.46–119.64) | 42.02 (31.72–60.27) |
| xml:bq | 11.31 (3.92–25.66) | 9.51 (4.19–23.87) | 7.32 (6.33–8.95) |
| xml:pugixml | 8.82 (2.67–21.59) | 8.27 (3.28–17.61) | 5.25 (4.41–6.40) |
| json+lz4:bq | 24.99 (8.06–84.64) | 23.30 (8.89–82.83) | 14.86 (9.88–25.41) |
| json+lz4:boost.json | 24.68 (8.11–72.52) | 22.96 (9.18–72.82) | 15.68 (10.15–26.42) |
| json+lz4:rapidjson | 34.06 (8.33–115.43) | 32.87 (9.19–117.74) | 20.47 (13.50–34.24) |
| json+lz4:nlohmann | 51.19 (12.59–167.18) | 52.67 (14.75–179.56) | 48.66 (29.78–75.85) |
| msgpack+lz4:bq | 12.93 (4.07–40.43) | 12.67 (4.77–42.17) | 8.24 (4.54–15.50) |
| msgpack+lz4:msgpack-cxx | 10.45 (3.47–37.99) | 10.44 (3.96–40.25) | 6.23 (2.20–13.71) |

- The `bqz:…/8` rows use 8 threads. The view rows over bqz decode into one buffer and build the
  view over it.
- `character-shape` and `texture-2582528830` hold one or a few very large binary Payloads.
  Every Format spends most of its time copying them, so the ratios are smallest there, and they
  depend most on the state of the heap (see [Fresh memory](#fresh-memory)). In the GCC run,
  bqz loads `character-shape` in 0.45× the time of bqd, because the bqd load paid for new
  memory mappings there and the bqz load did not.
- The `+lz4` rows include the LZ4 decompression or compression, in one thread.

File sizes relative to bqd (the bqd row is in MB):

| Format | base | character-shape | graphics | mesh1 | mesh2 | regular.anim | texture-2582528830 | Total |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| bqd (MB) | 21.2 | 23.8 | 14.2 | 123.1 | 59.3 | 4.2 | 33.6 | 279 |
| bqz | 0.96 | 0.06 | 0.89 | 0.59 | 0.73 | 0.46 | 0.32 | 0.58 (163 MB) |
| msgpack | 1.00 | 1.00 | 1.00 | 1.00 | 1.00 | 1.00 | 1.00 | 1.00 (279 MB) |
| msgpack+lz4 | 0.96 | 0.06 | 0.89 | 0.59 | 0.73 | 0.46 | 0.32 | 0.59 (163 MB) |
| cbor | 1.00 | 1.00 | 1.00 | 1.00 | 1.00 | 1.00 | 1.00 | 1.00 (279 MB) |
| bson | 1.00 | 1.00 | 1.00 | 1.00 | 1.00 | 1.00 | 1.00 | 1.00 (279 MB) |
| json | 1.33 | 1.33 | 1.33 | 1.33 | 1.33 | 1.33 | 1.33 | 1.33 (372 MB) |
| json+lz4 | 1.29 | 0.08 | 1.18 | 0.80 | 0.97 | 0.70 | 0.50 | 0.80 (222 MB) |
| xml | 1.33 | 1.33 | 1.33 | 1.33 | 1.33 | 1.33 | 1.33 | 1.33 (372 MB) |

Load time in ms, GCC 14 (in parentheses: relative to `bqd:bq-arena`):

| Row | base | character-shape | graphics | mesh1 | mesh2 | regular.anim | texture-2582528830 |
|---|---:|---:|---:|---:|---:|---:|---:|
| bqd:bq-arena | 1.98 (1) | 4.77 (1) | 1.13 (1) | 12.5 (1) | 7.28 (1) | 0.116 (1) | 2.00 (1) |
| bqd:bq | 2.13 (1.1) | 4.76 (1) | 1.27 (1.1) | 13.0 (1) | 6.90 (0.95) | 0.139 (1.2) | 2.00 (1) |
| bqd:bq-view | 0.0519 (0.026) | 0.000137 (2.9e-05) | 0.0356 (0.032) | 0.0974 (0.0078) | 0.0008 (0.00011) | 0.00457 (0.04) | 0.000192 (9.6e-05) |
| bqz:bq/1 | 3.43 (1.7) | 2.16 (0.45) | 2.26 (2) | 31.9 (2.5) | 12.5 (1.7) | 0.797 (6.9) | 6.69 (3.3) |
| bqz:bq-view/1 | 2.42 (1.2) | 2.00 (0.42) | 1.55 (1.4) | 71.1 (5.7) | 11.7 (1.6) | 0.667 (5.8) | 6.64 (3.3) |
| bqz:bq/8 | 2.85 (1.4) | 2.40 (0.5) | 1.86 (1.7) | 13.6 (1.1) | 6.08 (0.84) | 0.396 (3.4) | 3.34 (1.7) |
| bqz:bq-view/8 | 1.46 (0.74) | 0.795 (0.17) | 0.74 (0.66) | 18.9 (1.5) | 4.41 (0.61) | 0.269 (2.3) | 1.84 (0.92) |
| msgpack:bq | 2.26 (1.1) | 1.37 (0.29) | 1.31 (1.2) | 13.2 (1.1) | 5.40 (0.74) | 0.149 (1.3) | 1.98 (0.99) |
| msgpack:bq-arena | 2.07 (1) | 1.39 (0.29) | 1.15 (1) | 12.4 (0.99) | 5.30 (0.73) | 0.139 (1.2) | 1.99 (0.99) |
| msgpack:msgpack-cxx | 1.97 (0.99) | 1.36 (0.29) | 1.06 (0.94) | 12.3 (0.98) | 5.08 (0.7) | 0.118 (1) | 1.99 (0.99) |
| cbor:bq | 2.21 (1.1) | 1.40 (0.29) | 1.30 (1.2) | 12.3 (0.99) | 4.89 (0.67) | 0.165 (1.4) | 2.00 (1) |
| cbor:bq-arena | 2.04 (1) | 1.40 (0.29) | 1.14 (1) | 11.7 (0.93) | 4.82 (0.66) | 0.141 (1.2) | 1.99 (1) |
| bson:bq | 2.29 (1.2) | 1.88 (0.39) | 1.33 (1.2) | 12.9 (1) | 4.79 (0.66) | 0.17 (1.5) | 2.02 (1) |
| bson:bq-arena | 2.10 (1.1) | 1.89 (0.4) | 1.19 (1.1) | 12.1 (0.97) | 4.78 (0.66) | 0.124 (1.1) | 2.02 (1) |
| json:bq | 37.7 (19) | 41.8 (8.8) | 25.0 (22) | 220 (18) | 106 (15) | 7.27 (63) | 60.9 (30) |
| json:bq-arena | 38.9 (20) | 42.1 (8.8) | 25.4 (22) | 259 (21) | 106 (15) | 7.42 (64) | 60.9 (30) |
| json:boost.json | 24.7 (12) | 25.8 (5.4) | 15.7 (14) | 144 (11) | 64.9 (8.9) | 4.24 (37) | 37.5 (19) |
| json:boost.json-arena | 24.4 (12) | 25.9 (5.4) | 15.7 (14) | 184 (15) | 64.4 (8.9) | 4.26 (37) | 37.4 (19) |
| json:rapidjson | 60.2 (30) | 72.7 (15) | 39.9 (35) | 368 (29) | 172 (24) | 11.4 (99) | 99.3 (50) |
| json:nlohmann | 177 (89) | 230 (48) | 119 (106) | 1074 (86) | 517 (71) | 35.1 (303) | 301 (150) |
| xml:bq | 72.6 (37) | 82.5 (17) | 48.2 (43) | 423 (34) | 209 (29) | 14.2 (123) | 122 (61) |
| xml:bq-arena | 72.5 (37) | 81.9 (17) | 48.1 (43) | 424 (34) | 208 (29) | 14.2 (123) | 121 (61) |
| xml:pugixml | 31.0 (16) | 33.6 (7) | 20.1 (18) | 242 (19) | 90.6 (12) | 5.57 (48) | 47.2 (24) |
| json+lz4:bq | 42.9 (22) | 46.8 (9.8) | 28.4 (25) | 319 (25) | 132 (18) | 8.58 (74) | 68.8 (34) |
| json+lz4:boost.json | 44.9 (23) | 31.2 (6.6) | 19.6 (17) | 244 (19) | 91.2 (13) | 5.69 (49) | 45.3 (23) |
| json+lz4:boost.json-arena | 50.3 (25) | 47.8 (10) | 19.6 (17) | 282 (22) | 90.2 (12) | 5.65 (49) | 45.1 (23) |
| json+lz4:rapidjson | 87.0 (44) | 110 (23) | 44.2 (39) | 462 (37) | 191 (26) | 13.1 (113) | 108 (54) |
| json+lz4:nlohmann | 203 (102) | 243 (51) | 125 (111) | 1158 (93) | 531 (73) | 37.0 (320) | 307 (153) |
| msgpack+lz4:bq | 5.93 (3) | 4.70 (0.99) | 3.61 (3.2) | 88.8 (7.1) | 20.8 (2.9) | 0.916 (7.9) | 14.5 (7.2) |
| msgpack+lz4:msgpack-cxx | 5.41 (2.7) | 4.67 (0.98) | 3.31 (2.9) | 86.6 (6.9) | 21.4 (2.9) | 0.892 (7.7) | 14.3 (7.1) |

### Fresh memory

A load into a new arena writes every Payload byte into memory that the program has not used yet.
The operating system maps those pages on their first write, and that can cost more than the
copy. The `bq-arena-reuse` diagnostic rows load into an arena whose memory stays mapped between
loads (see [Rows](#rows)). Two `--diagnostics` runs on the samples
(`--formats=bqd,msgpack`, 2026-12-17), one with GCC 14 on Linux and one with MSVC 19.44 on
Windows, gave, relative to `bqd:bq-arena`:

| Sample | `bqd:bq-arena-reuse`, Linux | `msgpack:bq-arena-reuse`, Linux | `bqd:bq-arena-reuse`, Windows | `msgpack:bq-arena-reuse`, Windows |
|---|---:|---:|---:|---:|
| `base` | 1.01 | 1.02 | 0.45 | 0.50 |
| `character-shape` | 0.99 | 0.96 | 0.40 | 0.43 |
| `graphics` | 1.01 | 1.03 | 0.41 | 0.45 |
| `mesh1` | 0.96 | 0.96 | 0.51 | 0.51 |
| `mesh2` | 1.02 | 0.96 | 0.45 | 0.46 |
| `regular.anim` | 0.96 | 1.01 | 0.30 | 0.41 |
| `texture-2582528830` | 0.12 | 0.11 | 0.46 | 0.47 |
| geometric mean | 0.73 | 0.73 | 0.42 | 0.46 |

- **On Linux, only very large Payloads pay, and not on every run.** glibc gives very large
  blocks new mappings and returns them on free, so each load can map their pages again. In this
  run only `texture-2582528830` paid (8× slower than with mapped memory). In the GCC default run
  of the tables above, `character-shape` paid instead: its bqd load took 4.8 ms there and 1.4 ms
  here. This is why the sample ratios move between runs. Raising the glibc tunables
  `glibc.malloc.mmap_threshold` and `glibc.malloc.trim_threshold` keeps the pages mapped.
- **On Windows, every sample pays.** A load into memory that is already mapped takes 0.30–0.51×
  the time of a load into a new arena, on all 7 samples. The Windows rows spread more (15–45%
  for most of them), but every sample shows the same gain. This is also why the default
  `bq::doc` loads most samples faster than a new arena on Windows, probably because the heap
  reuses its freed blocks while a new arena takes new memory on each load. This cause is not
  yet confirmed.
- MessagePack shows the same, so the cost comes from the allocator and the operating system, not
  from the Format. To load many Documents in turn, keep one arena and its memory between the
  loads.

## Machines

All runs used 5 rounds of at least 0.3 s per row and 0.3 s warm-up (the default timing until
2026-12-17; see [Timing](#timing)), 8 threads
for the `bqz:…/8` rows, and no pinned CPU.

| Run | CPU | Memory | OS | Compiler | Power | Started | Total time |
|---|---|---|---|---|---|---|---|
| GCC 14 | AMD Ryzen 7 5800H with Radeon Graphics (16 logical) | 31.3 GiB | Linux 6.18.58.1-microsoft-standard-WSL2 x86_64, Debian GNU/Linux 13 (trixie), WSL | GCC 14.2.0, libstdc++ 20250315, NDEBUG | unknown | 2026-12-17 00:16 | 32:26 |
| Clang 19 | AMD Ryzen 7 5800H with Radeon Graphics (16 logical) | 31.3 GiB | Linux 6.18.58.1-microsoft-standard-WSL2 x86_64, Debian GNU/Linux 13 (trixie), WSL | Clang 19.1.7 (3+b1), libstdc++ 20250315, NDEBUG | unknown | 2026-12-17 00:48 | 32:24 |
| MSVC 19.44 | AMD Ryzen 7 5800H with Radeon Graphics (16 logical) | 63.9 GiB | Windows 10.0 build 19044 | MSVC 194435228, MSVC STL 143, NDEBUG | AC | 2026-12-16 23:38 | 32:31 |

The Linux runs show the power as `unknown`, because WSL2 does not report it.

## Method

One program, `benchmark` (`src/benchmark/`), measures every row. Each library works in its own
in-memory form (DOM), in its default mode, built with the same compiler and flags (`-O2`/`/O2`,
`NDEBUG`). The program measures speed only. The tests check that the content is correct.

### Data

The program reads all inputs from one data folder. It looks for the folder in this order:

1. the folder that `--data=DIR` names;
2. `data/` next to the program;
3. `dep/benchmark-data/` of the source tree that built the program (its absolute path is
   compiled in).

The program scans the folder and its sub-folders. All inputs are equal: sub-folders exist only
for attribution and management. An input is a stem, the file name without the Format extension,
with its sub-folder: for example `mesh1` or `boost-json/canada`.

**Input rule.** For each stem, the source is the existing file of the highest priority:
`bqd` > `bqz` > `msgpack` > `cbor` > `bson` > `json` > `xml`. The program makes every missing
measured Format from the source through a Document, and writes it next to the source as
`<stem>.<ext>`. This includes `<stem>.json.lz4` and `<stem>.msgpack.lz4`; the lz4 files are
never sources. An existing file is used as it is. To make a file again, delete it. The program
ignores `.md` and license files, and names other unknown files in one note line.

- **Conversion runs at startup**, one file at a time, before any timing. One header line of the
  result file gives the number of files made and the time. The first run on a new data folder
  converts about 2 GB.
- **The data folder must be writable.** If the program must make a file and cannot, it stops
  with an error.
- After the first run, every Format is in the folder. The result file then names the file of the
  highest priority as the source of each stem: for example `boost-json/canada.bqd`, which an
  earlier run made from `canada.json`.

**The data archive** unpacks as `benchmark-data/`:

| Path | Content |
|---|---|
| `README.md` | the input rule |
| `*.bqd` | our samples: real 3D asset Documents (`base`, `character-shape`, `graphics`, `mesh1`, `mesh2`, `regular.anim`, `texture-2582528830`) |
| `boost-json/` | the 14 benchmark files of Boost.JSON, unchanged (`canada`, `citm_catalog`, `twitter`, …; 15 MB), with `LICENSE_1_0.txt` and a `README.md` that names the source: Boost 1.92.0, `libs/json/bench/data/` |

Other third-party data goes into its own sub-folder, with its own license and attribution.

On a developer machine, `python build/fetch.py --benchmark` copies the Boost.JSON files into
`dep/benchmark-data/boost-json/` from the Boost release. It does not overwrite existing files.
Put our samples into `dep/benchmark-data/` from the archive.

### Formats and libraries

| Format | Barraquito rows | Third-party rows |
|---|---|---|
| `bqd` | `bq-arena`, `bq`, `bq-view` | |
| `bqz` | `bq/1`, `bq/N`, `bq-view/1`, `bq-view/N` | |
| `msgpack` | `bq-arena`, `bq` | `msgpack-cxx` |
| `cbor`, `bson` | `bq-arena`, `bq` | |
| `json` | `bq-arena`, `bq` | `boost.json`, `boost.json-arena`, `rapidjson`, `nlohmann` |
| `xml` | `bq-arena`, `bq` | `pugixml` |
| `json+lz4` | `bq` | `boost.json`, `boost.json-arena`, `rapidjson`, `nlohmann` |
| `msgpack+lz4` | `bq` | `msgpack-cxx` |

The `+lz4` Formats are the plain file in an LZ4 frame (level 1, 1 MiB blocks), compressed and
decompressed in the program with the linked lz4 library. The program builds with the libraries
and Formats that are in `dep/`. When one is not available, the program has no rows for it, and
a note line in the result file names it.

### Rows

A row name is `<format>:<row>`, for example `json:rapidjson` or `bqd:bq-arena`.

| Row | What one call does |
|---|---|
| `bq-arena` | `bq::<format>.read` into a `bq::pmr::doc` in a new `std::pmr::monotonic_buffer_resource` |
| `bq` | the read into a `bq::doc` (most Entries need one heap allocation); a save writes a `bq::doc` |
| `bq-view` | `bq::bqd.view`: a read-only Document View over the bytes, with no Payload copies |
| `bq/N`, `bq-view/N` | `bq::bqz.read` or `view` with N threads (a `bq::thread_pool` as the default Executor). N is 1 and the `--threads` value |
| `boost.json` | `boost::json::parse` (default storage); save: `serialize` |
| `boost.json-arena` | `parse` into a `monotonic_resource`, Boost.JSON's documented fast path |
| `rapidjson` | `Document::Parse` (default `MemoryPoolAllocator`); save: `Writer` into a `StringBuffer` |
| `nlohmann` | `json::parse`; save: `dump()` |
| `msgpack-cxx` | `msgpack::unpack` into an `object_handle` (a zone; `str` and `bin` copied into it); save: `pack` into an `sbuffer` |
| `pugixml` | `xml_document::load_buffer` (default flags); save: `save` with `format_raw` |
| `bq-arena-reuse` | diagnostic, with `--diagnostics`: the `bq-arena` read into an arena over one buffer that stays allocated between calls, so the timed calls write to memory that is already mapped |

- **Load rows time the parse only.** The program reads the file into memory before timing.
- **A load ends** when the Document is in memory and every binary value is available as
  contiguous bytes. For the text Formats, the third-party rows decode each base64 value into a
  new byte vector with Barraquito's `bq::base_decode`, so only the parsers differ.
- **Save rows write to memory.** A Barraquito row writes the Document loaded from the stem's
  source. A third-party row writes its own DOM, loaded once from its own Format's file. That DOM
  already holds the base64 text, so the third-party saves do not encode. This favors them.
- **A row that throws or reports an error** shows `failed` in the result file.

### Timing

- **Groups.** The load rows of one input are one group, and its save rows are another. The
  first row of a group is its reference: `bqd:bq-arena` for loads, `bqd:bq` for saves. The
  reference row always runs, also when a filter leaves it out.
- **Interleaved rounds.** The rows of a group run in turn, in rounds. Each round reverses the
  order of the round before. One sample calls the row until a minimum time has passed, and gives
  the time per call. Before the rounds, each row runs for the warm-up time.
- **`rel_time`** is the median over the rounds of `time of the row / time of the reference row`
  in the same round, so slow drift of the clock speed cancels. Above 1, the row is slower than
  the reference.
- **`ns`** is the median time of one call. **`spread`** is `(max − min) / median` of the row's
  rounds. **`bytes`** is the size of the stem's bqd file; **`MiB/s`** is `bytes` divided by
  `ns`, so all rows of a stem use the same size.

| Run | Rounds | Minimum per sample | Warm-up per row | Time with GCC 14 on the machine above (21 inputs) |
|---|---|---|---|---|
| default | 5 | 0.15 s | 0.1 s | about 16 min |
| `--quick` | 3 | 0.05 s | 0.05 s | about 5 min |

Longer timing does not make the results more accurate. Two runs with 5 rounds of 0.3 s, on
different days, differ by a median of 3.7% per parser row. A `--quick` run differs from a run
with 5 rounds of 0.3 s in the same session by only 1.6% (GCC 14, 2026-12-17). The sample rows
move between runs because of the heap state, which no timing value removes. The default keeps 5
rounds, so that the median still holds when two rounds are bad: Windows runs have more bad
rounds. To trust a sample number, run twice on different days.

For a smoke test, give tiny values and filters, for example `--rounds=1 --min-time=0.02
--warmup=0 --inputs=base`.

### Result file

Progress goes to the standard error. The result goes to `result-<host>.txt` in the current
folder; the program overwrites an existing file. The file holds everything that is necessary to
read it:

- the machine: CPU, logical CPUs, memory, operating system, power, compiler;
- the library versions, the Formats, the timing settings, the threads, the pinned CPU and the
  filters;
- the data folder, the conversion time and the source of each stem;
- note lines for missing libraries and Formats, failed conversions and ignored files;
- one line per row, then the total time.

## Run the benchmark

To run the program on a build or on another machine, and to make a laptop run steady, see
[Run the benchmark](../how-to/benchmark/run-the-benchmark.md). The options are in the
[`benchmark` reference](../reference/benchmark.md).

## Related

- [Memory and performance](memory-and-performance.md): why arenas and views are fast
- [The bqd and bqz Formats](bqd-and-bqz.md): the layout that makes loads fast
- [Run the benchmark](../how-to/benchmark/run-the-benchmark.md)
- [`benchmark` reference](../reference/benchmark.md): the options
- [Build reference](../reference/build.md): `crt=static` and the `benchmark` targets
