# Benchmarks

**TL;DR:** Gen1 and Gen2 MPCs make nearly the same stems. What differs is the time they take, and most MPCs haven't been timed yet.

## Speed

Seconds from SPLIT to the stems in the pool, with BS-RoFormer SW and all 6 stems. Empty means not measured.

### Gen2

All four have eight cores of the same kind: the MPC XL has more memory than the Live III, not more cores. The chips are from inMusic's published
device trees, as [read by Open MPC](https://github.com/open-mpc/mpc-vst-plugins/blob/main/docs/GEN2.md).

| | One G2 | Key 37 G2 | Live III | XL |
|---|---|---|---|---|
| Processor | RK3588S | RK3588S | RK3588 | RK3588 |
| Memory | 4 GB | 4 GB | 8 GB | 16 GB |
| 15 s sample | | | 31 to 33 | |
| 1 minute sample | | | 112 | |

### Gen1

All are 32-bit with four cores. Memory marked `?` is what we believe but haven't found a source for.

| | Live | Live II | X | X SE | One | One+ | Key 37 | Key 61 | Force |
|---|---|---|---|---|---|---|---|---|---|
| Memory | 2 GB ? | 2 GB | 2 GB ? | 4 GB | 2 GB | 2 GB | 2 GB | 4 GB | 2 GB ? |
| 15 s sample | | | | | | 193 | | | |
| 1 minute sample | | | | | | | | | |

The numbers so far are from [how it works](how-it-works.md) and [Gen1](gen1.md), and weren't made with the clips below. To add one, split `metal.wav`
from the clips with nothing playing, and note the MPC, its MPC OS and the steMPC version.

## Quality

`mise run bench:quality` splits three 15-second clips on a computer (macOS or Linux) in three ways:

- **Desktop**: what [`desktop/`](../desktop/README.md) makes, with the engine's own settings.
- **Gen2**: our engine with the settings of the plugin, 4-second chunks with a short crossfade.
- **Gen1**: the Gen1 engine and its 8-bit model, with the same settings.

The numbers are how many dB the difference between two versions is below the stem itself. Higher is closer: at 20 the difference has a tenth of the
stem's level. **They say how alike two versions are, not which one sounds better.** For that you need songs whose real stems are known, and these
clips don't have them.

| Clip | Stem | Stem level, dB from the song | Gen2 vs desktop | Gen1 vs desktop | Gen1 vs Gen2 |
|---|---|---|---|---|---|
| metal | Bass | -10 | 11 | 11 | 20 |
| metal | Drums | -4 | 14 | 15 | 22 |
| metal | Other | -14 | 14 | 14 | 23 |
| metal | Vocals | -103 | silent | silent | silent |
| metal | Guitar | -5 | 12 | 13 | 21 |
| metal | Piano | -22 | 9 | 9 | 24 |
| vocals and guitars | Bass | -39 | -3 | -1 | 4 |
| vocals and guitars | Drums | -11 | 17 | 17 | 27 |
| vocals and guitars | Other | -33 | 5 | 5 | 15 |
| vocals and guitars | Vocals | -3 | 22 | 21 | 29 |
| vocals and guitars | Guitar | -5 | 18 | 17 | 26 |
| vocals and guitars | Piano | -93 | silent | silent | silent |
| big band | Bass | -8 | 22 | 22 | 31 |
| big band | Drums | -12 | 18 | 18 | 27 |
| big band | Other | -2 | 26 | 26 | 34 |
| big band | Vocals | -68 | silent | silent | silent |
| big band | Guitar | -17 | 14 | 13 | 21 |
| big band | Piano | -12 | 16 | 16 | 24 |

Gen1 and Gen2 are closer to each other than either is to the desktop. Both are about equally far from it, so the settings make more of a difference
than the 8-bit model does. The bass of "vocals and guitars" is 39 dB below the song, so there is hardly anything to compare.

The clips are in `build/bench/clips`, and the stems of each in `build/bench/<clip>/<desktop, gen2 or gen1>/`. They aren't in the repository. Where the
clips are from is in `tools/bench/bench.py`.

To split a song of your own as an MPC would:

```bash
mise run bench:separate song.wav
mise run bench:separate --gen1 song.wav
```
