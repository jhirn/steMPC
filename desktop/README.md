# Stems on your computer

Splits songs into bass, drums, vocals, guitar, piano and other on Windows, macOS or a Linux PC. You don't need an MPC, the plugin or a copy of this repository. It uses the same model as steMPC's 6-stem split, BS-RoFormer SW.

## Split a song

1. Install [mise](https://mise.jdx.dev/getting-started.html).
2. Open a terminal in the folder with your song and run:

```sh
mise x uv -- uv run https://raw.githubusercontent.com/jhirn/steMPC/main/desktop/stems.py song.mp3
```

The stems go in a folder named `song stems`. WAV, AIFF, FLAC, MP3 and OGG files work, and you can give it several at once.

The first run downloads the engine and the model, about 350 MB, to `.cache/stempc` in your home folder. Delete that folder to get rid of them.

If you have [uv](https://docs.astral.sh/uv/) already, leave out `mise x uv --`.

## What it needs

- A Mac, or a PC with an Intel or AMD processor from about 2013 or later (AVX2). Linux on ARM doesn't work.
- On Windows, the [Visual C++ Redistributable](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist). Most PCs have it.
- On Linux, `libgomp1`. Most desktops have it.

The model's author states no license for it, so check before you release anything made with it.

## Test clips

`--clips` in place of a song downloads three 15-second clips that are hard to split, as WAVs that also load on an MPC:

| Clip | Why it is hard | From |
|---|---|---|
| `metal.wav` | Distorted guitars over bass and drums | [Once More Metal](https://opengameart.org/node/165075) by nene, CC0 |
| `vocals and guitars.wav` | Vocals against loud guitars | [Who's Listening Now?](https://archive.org/details/MARAV003A) by The Maravines, marked public domain |
| `big band.wav` | Horns, piano, guitar, bass and drums at once, and horns have no stem of their own | [The Gospel Truth](https://archive.org/details/TheGospelTruthFullBand) by The U.S. Army Blues, marked public domain |

## In a copy of this repository

| Command | What it does |
|---|---|
| `mise run stems song.mp3` | The same as above |
| `mise run stems --clips` | The test clips, into `clips` |
| `mise run stems:mpc song.mp3` | Builds the Gen2 MPC's own engine for a Mac or Linux PC and splits with that, to compare with an MPC. Needs a C++ compiler |

`stems` uses the graphics chip on a Mac, so it is faster than `stems:mpc`. For a fair comparison of speed or sound with an MPC, use `stems:mpc`.

## Other models

These need an Apple Silicon Mac. They are for hearing whether a model is worth bringing to the MPC. Each downloads its model the first time, and the results go in `desktop/stems`.

| Command | What you get |
|---|---|
| `mise run models:drumsep loop.wav` | Kick, snare, toms, hi-hat and cymbals |
| `mise run models:drumsep:old loop.wav` | The same from the older DrumSep, with ride and crash instead of cymbals |
| `mise run models:mvsep kick,snare loop.wav` | Single instruments with MVSep Mega 53, and what is left |
| `mise run models:sw song.wav` | The same 6 stems, with [mlx-audio-separator](https://pypi.org/project/mlx-audio-separator/) |
| `mise run models:list` | A list of the models the separator knows |
