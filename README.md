<h1 align="center">steMPC <sub><sup><i>(/ˌstɛm.piːˈsiː/)</i> An advanced stem splitter for MPC standalone.</sup></sub></h1>

<p align="center"><i><b>v0.3.1</b> · <a href="https://open-mpc.github.io/#p-stempc"><b>Get it on Open MPC</b></a> · <a href="CHANGELOG.md">changelog</a> · <a href="docs/manual.md">manual</a></i></p>

> [!NOTE]
> This is the README for the development version, which has things that aren't released yet. For the version you can install now, read the
> [v0.3.1 README](https://github.com/jhirn/steMPC/blob/v0.3.1/README.md).

<p align="center"><img src="docs/screenshots/split.png" width="560" alt="The SPLIT screen: the sample pool with a sample's stems listed under it, six stem buttons and SPLIT"></p>

## But why?

- High quality stem separation based on leading open source models
- Up to 2x faster than Stems Pro on a Live III
- Support for up to 6 stem groups: bass, drums, vocals, guitar, piano and other
  - (Roadmap) [Target specific instruments](docs/roadmap.md#single-instruments) with MVSep models
  - (Roadmap) [Take drum loops apart](docs/roadmap.md#drum-splitting) into kick, snare, cymbals and more
- [Merge stems](docs/manual.md#merging-stems) back together, like everything except the drums
- [Remove samples](docs/manual.md#removing-samples) from the pool without touching their files
- [Add your own models](docs/own-models.md) on Gen2
- More models for vocals, reverb and noise, right in the plugin
- Runs on Gen2 and Gen1, tested on the MPC Live III and MPC One+ with MPC OS 3.11
  - Gen1 is a lot slower: a 15-second sample takes a little over 3 minutes with 6 stems. [Read this first](docs/gen1.md)

<table>
<tr>
<td><img src="docs/screenshots/models.png" alt="The MODELS screen: each model with its size, stems, license, and a Get, Select or Selected button"></td>
<td><img src="docs/screenshots/splitting.png" alt="Denoise splitting a sample into Clean and Noise, at 36% with 29 seconds left"></td>
</tr>
</table>

## Install

> [!CAUTION]
> Unofficial software. Back up your MPC first.

1. In **Preferences > Enhancements**, turn on **Enable Enhancements**, **External Plugin Support** and **Unverified Controller Scripts**.
   Power the MPC off and on.
2. Install from [Open MPC](https://open-mpc.github.io/#p-stempc), or copy `portable/jhirn - VST - steMPC` from the
   [latest release](https://github.com/jhirn/steMPC/releases/latest) into `VST2 Plugins` on the internal drive and restart.
   [Gen1](docs/gen1.md) needs the `armv7` zip, Gen2 the `aarch64` one.
3. Add **steMPC** as an insert effect and get **BS-RoFormer SW** (350 MB) under **MODELS**.
4. Restart once more to connect it to the sample pool.
5. Load a sample into your project. steMPC lists what's in the project, not the files on your drives
   ([list empty?](docs/manual.md#where-are-my-samples)).

Playback stops during a split. Some models are non-commercial or state no license, so check before you release anything.

## What's next

- [Single instruments](docs/roadmap.md#single-instruments), like sax or violin
- [Drums split](docs/roadmap.md#drum-splitting) into kick, snare, toms, hi-hat and cymbals
- [Groups](docs/roadmap.md#groups), to get merged stems straight from a split
- Stems on a new track with pads assigned
- A 4-stem model with a clear license
- Deeper splits of a stem

[Roadmap](docs/roadmap.md) · [How it works](docs/how-it-works.md) · [Contributing](CONTRIBUTING.md) · [Gen1 notes](docs/gen1.md) ·
[Tell me how it runs on your MPC](https://github.com/jhirn/steMPC/issues)

## Credits

[MIT](LICENSE). The Gen1 engine is by [@anthonytheinventor](https://github.com/anthonytheinventor). Built on [BSRoformer.cpp](https://github.com/chenmozhijin/BSRoformer.cpp), [ggml](https://github.com/ggml-org/ggml),
[BS-RoFormer](https://github.com/lucidrains/BS-RoFormer), [Lucide](https://lucide.dev) and
[Open MPC](https://github.com/open-mpc/mpc-vst-plugins). Models belong to their authors.

Not affiliated with Akai Professional, inMusic or Hugging Face. MPC is a trademark of Akai Professional and inMusic.
