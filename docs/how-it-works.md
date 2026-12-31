# How it works

```
 MPC app                                  outside MPC
┌──────────────────────────┐   commands   ┌──────────────────────┐        ┌─────────────────┐
│ plugin (screen, preview) │ ───────────► │ stemmerd (service)   │ ─────► │ bs_roformer-cli │
│                          │ ◄─────────── │ download, find files,│ ◄───── │ (the engine)    │
│                          │    state     │ mix, save            │  WAVs  └─────────────────┘
│ controller script (Lua)  │ ◄─────────── │                      │
│ adds to the sample pool  │ ───────────► │                      │
└──────────────────────────┘ job / answer └──────────────────────┘
```

**Plugin.** An insert effect that passes the track's audio through and mixes previews on top (the service decodes them to
`/run/stempc/preview.raw`). It starts the service as its own systemd unit when it isn't running, sends it short commands
(`/run/stempc/cmd.sock`) and shows what it reports (`/run/stempc/state`). A crash in the service or the engine
can't take MPC down.

**Service.** Runs until the MPC is turned off. When its program file was replaced (an update), it restarts as the new one.

**Uninstall.** Open MPC keeps a plugin's own data through updates and through an uninstall. We only want the first, so `tools/release/finish_zip.py`
changes the uninstaller in the release zip, which the Plugin Manager runs too: it also removes the models, on every attached drive, and the
controller script. For tools that don't use that uninstaller, the service does the same once its program has been gone for 30 seconds
and steMPC is no longer in MPC's list of plugins. `tools/release/uninstall_test.sh` checks an update and an uninstall on every release build.

**Controller script.** Only MPC's Lua scripts can add a sample to the pool (`mpc.samples.AddSample`). MPC connects scripts to MIDI
ports only while it starts, so ours names no port. Twice a second it looks at `pool-job`, a small file next to itself. MPC gives unverified
scripts no file functions, so a job is a line of Lua for `loadfile`, and the script answers by printing, which ends up in the system log
where the service reads it. The service asks it five things: *are you there*, *list the pool*, *stop playback*,
*add these files*, and *remove these samples* (`mpc.samples.RemoveSample`).

**Pool samples.** The script says when the project's samples change, and the service then asks for the list. MPC tells a sample's name and
length, not where its file is. When one is picked, the service looks for a WAV with that name and exactly that length: beside the last
stems, in each drive's `Samples` and `MPC Documents`, then in the rest of the drives except the big libraries (`Expansions` alone can hold
40,000 files). Stems go to `Samples/steMPC` on the sample's drive, not beside it: that may be a project's folder, which MPC manages.

**Progress.** The engine reports once per chunk. The time left comes from how long this run's chunks took on this MPC, so none is
shown before the first chunk is done.

**Engine.** BSRoformer.cpp on all eight cores. `engine/gen2/patches/ggml.patch` adds half-precision kernels for them, which only 16-bit float (`F16`)
models use. Audio is processed in 4-second chunks with a 0.33 s crossfade, about 7 s per chunk. Most of the speed comes from three things:

- *Work is handed out in small pieces.* The four slow Cortex-A55 cores add about a fifth, and a core that MPC is using doesn't hold up the
  rest. Split evenly, eight cores were far slower than four. The slow cores have their own version of the matrix kernel, because they can't reorder instructions.
- *Groups of steps run in one pass* (`bsr_fuse.h`), 64 rows at a time, so what is between them stays in the cache.
- *Nothing heavy runs one number at a time.* ggml did that for tanh, GELU and the rotary embedding.

The GPU was tried and was slower.

**Models.** `service/catalog.json` lists them, written by `tools/models/catalog.py`: each a file on Hugging Face at a pinned revision, with its size
and SHA-256. Its stem names come from the author's config. The ones marked `old` aren't offered
anymore, and are listed only on an MPC that has them. Nothing is asked of Hugging Face before INSTALL. Many models
come as `BF16`, which the fast kernels don't take; the service turns those into `F16` after the download, in place, since both use two bytes.
On a test mix the converted model's output was 58 dB from the original's.

On a Gen1 MPC the service then has the engine make an 8-bit version, and removes the download. Until that is done the checked download is
called `.gen1`, so a conversion that was broken off starts again from there. More in [gen1.md](gen1.md).

**Splits.** A model always makes all its stems, so a split takes the same time however many are switched on. The ones that are off
are not saved. For a model that only gives one, such as the vocals, what is left of the sample is the other. The list marks a
sample as a stem when `Samples/steMPC` has a stem with its name and length. All of a sample's stems share a folder there. Its `.stempc.json`
has the checksum of the sample's audio, and which model made which stem or found it silent. That is how a split knows what it can skip. Another
sample of the same name, or an edited one, gets a folder and names with a number.
When the stems would clip, all of them are turned down by the same amount, so they still add up to the original.

**Merging.** The service adds up the picked stems' files and writes the sum beside them, turned down if it would clip. The name has the same form as a stem's, so the
list puts it under the same sample. A file of that name with other audio is left alone, and the new one gets a number.

**Removing.** A sample can be picked once the service has found a file of it that isn't in a project's data folder or MPC's `Temporary Files`. After the script has removed the
samples, the service lists the pool again to see that they are gone.

## Measured on an MPC Live III, MPC OS 3.11

| | |
|---|---|
| One 4-second chunk, 6 stems, engine only | 6.9 s |
| 15 s sample, 6 stems | 31 to 33 s |
| 1 minute sample, 6 stems | 112 s |
| Engine memory | about 750 MB for 15 s, 1 GB for 1 minute |
| Highest temperature | 76 °C, for the 1 minute sample |

**Lists on the screen.** The service sends whole lists; the plugin keeps the place and fills the rows that are visible. MPC reports a touch
only when it starts, so a press counts as a tap when the finger hasn't moved after a fifth of a second. `plugin/touch_rows.py` makes the
invisible rows for this out of the screen builder's sliders. `tools/device/shot.py` and `tools/device/touch.c` take real screenshots of an MPC and touch it. `tools/device/look.sh` puts
a change on a running MPC in about 20 seconds and takes a picture.
