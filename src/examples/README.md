# Examples

Small programs that use Barraquito. Each program can be read alone. The
[tutorials](../../doc/tutorials/) explain them step by step.

| Program | Shows |
|---|---|
| `config.cpp` | Read `app.json`, query and change values, merge `override.yaml` over it, write JSON and YAML |
| `mesh.hpp` | The Locators of a triangle mesh Document: vertex streams, faces and properties |
| `mesh_write.cpp` | Build a terrain mesh of binary arrays and metadata, write `terrain.bqd` and `terrain.bqz` |
| `mesh_read.cpp` | Map `terrain.bqd` and `terrain.bqz` into Document Views, borrow the arrays without a copy, check the data |

## Build

```sh
cd build
scons toolchain=gcc variant=release examples
```

The programs go to `bin/<config>/examples/`. `config` needs JSON and YAML; `mesh_write` and
`mesh_read` need bqd and bqz (lz4).

## Run

Run the programs from a directory that holds the input files. They write their output files to the
current directory.

```sh
cd src/examples
../../bin/gcc-release/examples/config              # reads app.json and override.yaml
../../bin/gcc-release/examples/mesh_write 256      # writes terrain.bqd and terrain.bqz
../../bin/gcc-release/examples/mesh_read           # reads them back
```
