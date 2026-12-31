# Stems on your computer

Splits a song into bass, drums, vocals, guitar, piano and other. No MPC needed.

[Install mise](https://mise.jdx.dev/getting-started.html), then:

```bash
git clone https://github.com/jhirn/steMPC && cd steMPC/desktop
mise install
mise run separate song.wav
```

mise asks once whether you trust this folder's `mise.toml`. Say yes.

The stems go in a folder named after the file, `<file-name> stems/`, so `song.wav` gives you:

```
song stems/
  Bass.wav  Drums.wav  Guitar.wav  Other.wav  Piano.wav  Vocals.wav
```

MP3, FLAC, AIFF and OGG work too. The first run downloads the model (350 MB).
