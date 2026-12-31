# Stems on your computer

Splits a song into bass, drums, vocals, guitar, piano and other. No MPC needed.

1. Install [mise](https://mise.jdx.dev/getting-started.html)
2. Get this repository: `git clone https://github.com/jhirn/steMPC && cd steMPC`
3. `mise install`
4. `mise run separate input.wav`

The stems land in `input stems`. MP3, FLAC, AIFF and OGG work too. The first run downloads the model (350 MB).

Want something hard to split? `mise run separate --clips` gets three test clips.

To hear what an MPC makes, on a Mac or Linux PC:

- `mise run separate:mpc input.wav` for Gen2
- `mise run separate:mpc --gen1 input.wav` for Gen1
