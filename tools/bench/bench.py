"""Splits with the MPCs' own engines and settings on a computer, and compares the results. See docs/benchmarks.md.

  bench.py separate [--gen1] song...    what an MPC makes, in "song gen2 stems" or "song gen1 stems"
  bench.py clips                        only get the test clips, into "clips"
  bench.py quality                      the test clips every way, in build/bench, and a table of the differences
"""
import os, pathlib, subprocess, sys, tempfile

import numpy, soundfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "desktop"))
import stems

# Recordings that are hard to split, each with where its busiest 15 seconds start.
CLIPS = [
    # Distorted guitars over bass and drums. Once More Metal by nene, CC0: https://opengameart.org/node/165075
    ("metal", 13, "https://opengameart.org/sites/default/files/once_more_metal.wav", "ae26bbdf270f0dccb75409a5f3552e43fad64a28b05c30111a74cfa73ced0d02"),
    # Vocals against guitars. Who's Listening Now? by The Maravines, marked public domain: https://archive.org/details/MARAV003A
    ("vocals and guitars", 148, "https://archive.org/download/MARAV003A/04%20Who%27s%20Listening%20Now-.wav", "48dae667d54667785580cef85ca0ae0a19788e809a563cd877c437977df62656"),
    # A big band, whose horns have no stem of their own. The Gospel Truth by The U.S. Army Blues, marked public domain:
    # https://archive.org/details/TheGospelTruthFullBand
    ("big band", 158, "https://archive.org/download/TheGospelTruthFullBand/the-gospel-truth-full-band.mp3", "922f833d5b456fefbb8f24f42793372316473d6fe0747b39bcb58807fdea8b7e"),
]

BUILT, OUT = ROOT / "build/desktop", ROOT / "build/bench"
SETTINGS = ["--chunk-size", "176400", "--overlap", "1"]  # as on the MPC: service/job.go
os.environ |= {"BSR_XFADE": "14336", "BSR_THREADS": "8"}  # the desktop's engine doesn't know these


def eight_bit(cli, model):
    """The model as a Gen1 MPC converts it."""
    small = model.with_name("bs_roformer_sw_6stem-8bit.gguf")
    if not small.exists():
        print("converting the model to 8 bits, once")
        part = small.with_name(small.name + ".part")
        subprocess.run([cli, "-make", model, part], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        part.replace(small)
    return small


def clips():
    folder = pathlib.Path("clips")
    folder.mkdir(exist_ok=True)
    for name, start, url, sha256 in CLIPS:
        if (folder / f"{name}.wav").exists():
            continue
        with tempfile.TemporaryDirectory() as tmp:
            song = stems.fetch(url, sha256, pathlib.Path(tmp) / (name + pathlib.Path(url).suffix))
            x, rate = soundfile.read(song, start=start * RATE, frames=15 * RATE, always_2d=True)
        soundfile.write(folder / f"{name}.wav", x, rate, "PCM_16")  # what an MPC loads
    print(f'the test clips are in "{folder}"')


def model():
    return stems.fetch(*stems.MODEL, stems.HOME / stems.MODEL[0].rsplit("/", 1)[1])


def mpc(song, gen, out):
    cli = BUILT / ("gen1" if gen == "gen1" else "bs_roformer-cli")
    stems.split(song, cli, eight_bit(cli, model()) if gen == "gen1" else model(), out, SETTINGS, processor=True)


def level(x):
    return 10 * numpy.log10(numpy.mean(numpy.square(x, dtype="float64")) + 1e-12)


def quality():
    OUT.mkdir(parents=True, exist_ok=True)
    os.chdir(OUT)
    clips()
    rows = []
    for name, *_ in CLIPS:
        song = pathlib.Path(f"clips/{name}.wav")
        out = {gen: pathlib.Path(name) / gen for gen in ("desktop", "gen2", "gen1")}
        stems.split(song, stems.engine(), model(), out["desktop"])
        for gen in ("gen2", "gen1"):
            mpc(song, gen, out[gen])
        mix = level(stems.read(song))
        for stem in stems.STEMS:
            y = {gen: soundfile.read(d / f"{stem}.wav")[0] for gen, d in out.items()}
            loud = level(y["desktop"]) - mix
            # how far below the stem the difference is; a stem 40 dB below the song is as good as silent
            diff = [f"{level(y['desktop']) - level(y[g] - y['desktop']):.0f}" if loud > -40 else "silent" for g in ("gen2", "gen1")]
            same = f"{level(y['gen2']) - level(y['gen1'] - y['gen2']):.0f}" if loud > -40 else "silent"
            rows.append(f"| {name} | {stem} | {loud:.0f} | {diff[0]} | {diff[1]} | {same} |")
    print("\n| Clip | Stem | Level in the song | Gen2 vs desktop | Gen1 vs desktop | Gen1 vs Gen2 |\n|---|---|---|---|---|---|")
    print("\n".join(rows))


if sys.argv[1:] == ["quality"]:
    quality()
elif sys.argv[1:] == ["clips"]:
    clips()
elif sys.argv[1:2] == ["separate"] and len(sys.argv) > 2:
    gen = "gen1" if "--gen1" in sys.argv else "gen2"
    for s in sys.argv[2:]:
        if s != "--gen1":
            mpc(pathlib.Path(s), gen, pathlib.Path(f"{pathlib.Path(s).stem} {gen} stems"))
else:
    sys.exit(__doc__)
