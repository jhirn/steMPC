# Contributing

## Setup

You need [mise](https://mise.jdx.dev) and Docker. mise installs Go, Lua, Python and stylua. A checkout builds on macOS and Linux.

```sh
mise run ci        # lint and all tests, no MPC needed: what GitHub runs on every push
mise run release   # build everything and package dist/steMPC-<version>-mpc-aarch64.zip
mise run preview   # draw the plugin's screen to tmp/page_*.png
```

The first `mise run release` also downloads a compiler and builds the engine, which takes a few minutes.

## Where things are

| Folder | What |
|---|---|
| `plugin/` | The screen: a VST2 insert effect (`engine.c`), its layout and its style |
| `service/` | `stemmerd` (Go): downloads, runs the engine, writes the stems |
| `script/` | The controller script that adds stems to the sample pool |
| `patches/`, `build.sh`, `toolchain/` | The separation engine: pinned sources, our changes, the cross-compiler setup |
| `engine-gen1/`, `build-gen1.sh` | The engine for the 32-bit MPCs |
| `tests/` | The controller script against a stand-in for MPC |
| `bench/`, `tools/` | Timing and comparison tools; model converters |
| `catalog/` | Our entry for the Open MPC catalog, kept in step with the one there |

The 32-bit MPCs: [docs/gen1.md](docs/gen1.md). How the parts work together: [docs/how-it-works.md](docs/how-it-works.md). Test on an MPC: [docs/device-test.md](docs/device-test.md).
Releases: [docs/RELEASING.md](docs/RELEASING.md).

## Rules that keep projects and MPCs safe

- Never reorder or remove entries in `plugin/params.json`, or change `uid` in `plugin/vst.json`: saved projects depend on them.
- The plugin runs inside MPC, so it does nothing slow there. Work belongs in the service.
- The controller script runs on MPC's screen thread: short steps on a timer, and nothing while a popup is open.
- A new model needs its licence, size and SHA-256 in `tools/models.py`, which writes `service/catalog.json`.
