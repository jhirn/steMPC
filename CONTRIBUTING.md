# Contributing

## Setup

You need [mise](https://mise.jdx.dev) and Docker. mise installs Go, Lua, Python and stylua. A checkout builds on macOS and Linux.

```sh
mise run ci        # lint and all tests, no MPC needed: what GitHub runs on pull requests and for a release
mise run release   # build everything and package build/dist/steMPC-<version>-mpc-aarch64.zip
mise run preview   # draw the plugin's screen to tmp/page_*.png
```

The first `mise run release` also downloads a compiler and builds the engine, which takes a few minutes.

To hear what an MPC makes without one, `mise run bench:separate song.wav`, or `mise run bench:separate --gen1 song.wav`. `mise run bench:quality` compares them: [docs/benchmarks.md](docs/benchmarks.md).

## Where things are

| Folder | What |
|---|---|
| `plugin/` | What runs inside MPC: the screen (a VST2 insert effect), its pictures in `art/`, and in `script/` the controller script that adds stems to the sample pool |
| `service/` | `stemmerd` (Go): downloads models, runs the engine, writes the stems |
| `engine/` | The separation engine: `gen2/` has pinned sources, our patches and the cross-compiler setup, `gen1/` is the one for the 32-bit MPCs |
| `desktop/` | A stem splitter for computers. It stands on its own, with its own `mise.toml`, and the plugin doesn't use it |
| `tools/` | `release/` packages the plugin, `device/` installs on a development MPC, `models/` makes the model list and converts models, `bench/` times and compares |
| `docs/` | The manual, how it works, and how to test and release |

Everything that is built goes in `build/`, except the plugin, which Open MPC's tools put in `plugin/build/`.

`tested.json` stays in the top folder: Open MPC's catalog reads it from there on `main`.

The 32-bit MPCs: [docs/gen1.md](docs/gen1.md). How the parts work together: [docs/how-it-works.md](docs/how-it-works.md). Test on an MPC: [docs/device-test.md](docs/device-test.md).
Releases: [docs/RELEASING.md](docs/RELEASING.md).

## Rules that keep projects and MPCs safe

- Never reorder or remove entries in `plugin/params.json`, or change `uid` in `plugin/vst.json`: saved projects depend on them.
- The plugin runs inside MPC, so it does nothing slow there. Work belongs in the service.
- The controller script runs on MPC's screen thread: short steps on a timer, and nothing while a popup is open.
- A new model needs its licence, size and SHA-256 in `tools/models/catalog.py`, which writes `service/catalog.json`.
