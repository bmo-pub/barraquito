# Tutorials

Lessons for developers who are new to Barraquito. Do them in order. Each one takes about 20
minutes and ends with a working program.

| Tutorial | You build |
|---|---|
| [1. Your first Document](01-first-document.md) | a program that reads a JSON configuration, changes it, layers a YAML file over it, and writes JSON and YAML |
| [2. Model a triangle mesh](02-mesh-document.md) | a terrain mesh of binary arrays and metadata in one Document, written to bqd and bqz |
| [3. Load a mesh without a copy](03-save-and-load-binary.md) | a reader that uses the arrays directly from a file mapping |
| [4. Inspect and edit Documents with `bqt`](04-inspect-with-bqt.md) | command lines that inspect, extract and edit the mesh file |

The finished programs are in [`src/examples`](../../src/examples/).
