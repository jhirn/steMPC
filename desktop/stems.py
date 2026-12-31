# /// script
# requires-python = ">=3.10"
# dependencies = ["numpy", "soundfile", "soxr"]
# ///
"""Splits songs into 6 stems on a computer: bass, drums, vocals, guitar, piano and other. Windows, macOS and Linux PCs; no MPC needed.

  uv run stems.py song.mp3 ...     the stems go in "song stems", in the folder you are in
  uv run stems.py --clips          download three test clips that are hard to split into "clips"

The first run downloads the engine (under 1 MB) and the model (350 MB) to ~/.cache/stempc.
"""
import argparse, hashlib, os, pathlib, platform, re, stat, subprocess, sys, tarfile, tempfile, time, urllib.request, zipfile

import numpy, soundfile, soxr

HOME = pathlib.Path(os.environ.get("STEMPC_HOME", pathlib.Path.home() / ".cache/stempc"))
RATE, CHUNK, CROSSFADE = 44100, 176400, 14336  # as on the MPC: service/job.go

# The engine steMPC's own is made from, as its author builds it. The PC ones need AVX2. The one for Linux on ARM is left out: it needs SVE,
# which few such computers have.
RELEASE = "https://github.com/chenmozhijin/BSRoformer.cpp/releases/download/v0.1.0/BSRoformer-"
ENGINES = {
    ("Darwin", "arm64"): ("macos-arm64.tar.xz", "d0fc45181d31dcceea99c3828378f4a7376e52e7fdbc43e29a07e806785b4c9a"),
    ("Darwin", "x86_64"): ("macos-x64.tar.xz", "9672c9c10128df822395fb7ef2a1a52f5ed7becbae2af349351a38a1af333379"),
    ("Linux", "x86_64"): ("linux-x64-cpu.tar.xz", "bc0f20237b9ed263582ebd0844dfc7dbb61309a67c31f4a8d7ba156e21292c77"),
    ("Windows", "AMD64"): ("windows-x64-msvc.zip", "e002811d56605bce6a51c275cf8f9ba447a3707771289ea6fbcca7f4d3e9ba1f"),
}
# BS-RoFormer SW, the same file as in service/catalog.json
MODEL = ("https://huggingface.co/studio409/BSRoformer-SW-6Stem-GGUF/resolve/fcb2eb0f60cb1135a4cdffe6c40de43c53ee07a9/bs_roformer_sw_6stem-F16.gguf",
         "f4bb0d024db4cbb1d38c043652f7277d830e25babafcf013403ee7344641a82a")
STEMS = ["Bass", "Drums", "Other", "Vocals", "Guitar", "Piano"]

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


def fetch(url, sha256, to):
    """Downloads a file, once, and only keeps it if it is the one we know."""
    if to.exists():
        return to
    to.parent.mkdir(parents=True, exist_ok=True)
    part, h, got = to.with_name(to.name + ".part"), hashlib.sha256(), 0
    with urllib.request.urlopen(url, timeout=60) as r, part.open("wb") as f:
        size = int(r.headers.get("Content-Length") or 0)
        while b := r.read(1 << 20):
            h.update(b)
            f.write(b)
            got += len(b)
            show(f"downloading {to.name}: {got >> 20} of {size >> 20} MB" if size >> 20 else f"downloading {to.name}")
    show()
    if h.hexdigest() != sha256:
        part.unlink()
        sys.exit(f"{url} is not the file we expected, so it was not kept")
    part.replace(to)
    return to


def show(text=""):
    if sys.stdout.isatty():
        print("\r\033[K" + text, end="", flush=True)


def engine():
    kind = (platform.system(), platform.machine())
    if kind not in ENGINES:
        sys.exit(f"there is no engine for {' '.join(kind)}")
    name, sha256 = ENGINES[kind]
    folder = HOME / ("engine-v0.1.0-" + name.split(".")[0])
    exe = "bs_roformer-cli.exe" if kind[0] == "Windows" else "bs_roformer-cli"
    if not folder.exists():
        packed = fetch(RELEASE + name, sha256, HOME / name)
        new = pathlib.Path(tempfile.mkdtemp(dir=HOME))
        with zipfile.ZipFile(packed) if name.endswith(".zip") else tarfile.open(packed) as a:
            a.extractall(new, **({} if name.endswith(".zip") else {"filter": "data"}))
        for lib in list(new.rglob("lib*")):  # packed as libggml.0.15.1.dylib or libggml.so.0.15.1, but looked for without the ".15.1"
            lib.rename(lib.with_name(re.sub(r"(\.\d+)\.\d+\.\d+(\.dylib)?$", r"\1\2", lib.name)))
        new.replace(folder)
        packed.unlink()
    path = next(folder.rglob(exe))
    path.chmod(path.stat().st_mode | stat.S_IXUSR)
    return path


def read(path):
    try:
        x, rate = soundfile.read(path, dtype="float32", always_2d=True)
    except soundfile.LibsndfileError as e:
        sys.exit(f"can't read {path}: {e.error_string} WAV, AIFF, FLAC, MP3 and OGG work.")
    x = numpy.repeat(x, 2, 1) if x.shape[1] == 1 else x[:, :2]
    return x if rate == RATE else soxr.resample(x, rate, RATE)


def eight_bit(cli, model):
    """The model as a Gen1 MPC converts it."""
    small = model.with_name("bs_roformer_sw_6stem-8bit.gguf")
    if not small.exists():
        print("converting the model to 8 bits, once")
        part = small.with_name(small.name + ".part")
        subprocess.run([cli, "-make", model, part], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        part.replace(small)
    return small


def split(path, cli, model, threads, kind=""):
    x = read(path)
    out = pathlib.Path(f"{path.stem}{kind} stems")
    env = os.environ | {"BSR_XFADE": str(CROSSFADE)}  # for steMPC's own build of the engine; the author's doesn't know it
    env |= {"DYLD_LIBRARY_PATH": str(cli.parent), "LD_LIBRARY_PATH": str(cli.parent)}
    if threads:
        env |= {"BSR_FORCE_CPU": "1", "BSR_THREADS": str(threads)}
    with tempfile.TemporaryDirectory() as tmp:
        tmp = pathlib.Path(tmp)
        soundfile.write(tmp / "in.wav", x, RATE, "FLOAT")
        start, said = time.time(), b""
        p = subprocess.Popen([cli, model, tmp / "in.wav", tmp / "out.wav", "--chunk-size", str(CHUNK), "--overlap", "1"], env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        while b := p.stdout.read1(4096):
            said = (said + b)[-4000:]
            if done := re.findall(rb"(\d+(?:\.\d+)?) ?%", said):
                show(f"{path.name}: {float(done[-1]):.0f} %")
        show()
        if p.wait() and "BSR_FORCE_CPU" not in env:
            print(f"{path.name}: the graphics chip didn't work, trying the processor")
            return split(path, cli, model, os.cpu_count())
        if p.returncode:
            sys.exit(f"{path.name}: the engine stopped ({p.returncode})\n{said.decode(errors='replace')}")
        took = time.time() - start
        out.mkdir(exist_ok=True)
        for i, stem in enumerate(STEMS):
            y, _ = soundfile.read(tmp / f"out_stem_{i}.wav", dtype="float32")
            soundfile.write(out / f"{stem}.wav", y, RATE, "FLOAT")
    print(f'{path.name}: {len(x) / RATE:.0f} s of audio in {took:.1f} s, stems in "{out}"')


def clips():
    folder = pathlib.Path("clips")
    folder.mkdir(exist_ok=True)
    for name, start, url, sha256 in CLIPS:
        if (folder / f"{name}.wav").exists():
            continue
        with tempfile.TemporaryDirectory() as tmp:
            song = fetch(url, sha256, pathlib.Path(tmp) / (name + pathlib.Path(url).suffix))
            x, rate = soundfile.read(song, start=start * RATE, frames=15 * RATE, always_2d=True)
        soundfile.write(folder / f"{name}.wav", x, rate, "PCM_16")  # what an MPC loads
    print(f'the test clips are in "{folder}"')


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("songs", nargs="*", type=pathlib.Path)
    a.add_argument("--clips", action="store_true", help="download the test clips")
    a.add_argument("--mpc", type=pathlib.Path, metavar="FOLDER", help="use the MPC's own engine, built in this folder")
    a.add_argument("--gen1", action="store_true", help="with --mpc: the engine and 8-bit model of the Gen1 MPCs")
    a = a.parse_args()
    if a.gen1 and not a.mpc:
        sys.exit("--gen1 goes with separate:mpc")
    if a.clips:
        clips()
    elif not a.songs:
        sys.exit("which song? For example: uv run stems.py song.mp3")
    if missing := [str(s) for s in a.songs if not s.is_file()]:
        sys.exit("no such file: " + ", ".join(missing))
    if a.songs:
        cli, model = a.mpc.resolve() / ("gen1" if a.gen1 else "bs_roformer-cli") if a.mpc else engine(), fetch(*MODEL, HOME / MODEL[0].rsplit("/", 1)[1])
        if a.gen1:
            model = eight_bit(cli, model)
        for s in a.songs:
            split(s, cli, model, 8 if a.mpc else None, " gen1" if a.gen1 else " gen2" if a.mpc else "")


if __name__ == "__main__":
    main()
