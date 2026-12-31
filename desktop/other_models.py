# Splits files with other models, on an Apple Silicon Mac: mlx-audio-separator's own, and some it doesn't list.
#   python other_models.py sw file.wav...            6 stems, with BS-RoFormer SW
#   python other_models.py drumsep file.wav...       kick, snare, toms, hh and cymbals in one go, with jarredou's newer DrumSep
#   python other_models.py kick,snare,toms,hh file.wav...   single instruments, with MVSep Mega 53
# MVSep's go in the order given, each on what the ones before it left. Side by side they would overlap: the toms model also takes
# the kick. "rest" is what is left at the end, so all of it adds up to the file.
import logging, pathlib, sys, time, urllib.request
import numpy as np, soundfile
from mlx_audio_separator.core import Separator

MVSEP = "https://huggingface.co/noblebarkrr/BS-Roformer-MVSep-Mega-53-stems/resolve/main/v1/bs_mega_53stem_"
DRUMSEP = "https://huggingface.co/xavriley/source_separation_mirror/resolve/main/"
HERE = pathlib.Path(__file__).resolve().parent
MODELS, STEMS = HERE / "models", HERE / "stems"
LISTED = {"sw": ("BS-Roformer-SW.ckpt", "BS-RoFormer SW"), "drumsep:old": ("MDX23C-DrumSep-aufr33-jarredou.ckpt", "DrumSep")}
RATE = 44100


def fetch(name, weights, config):
    for url, to in ((weights, MODELS / f"{name}.ckpt"), (config, MODELS / f"{name}.yaml")):
        if not to.exists():
            print("downloading", to.name)
            tmp = to.with_suffix(".part")
            urllib.request.urlretrieve(url, tmp)
            tmp.rename(to)
    return f"{name}.ckpt"


class Ours(Separator):
    def download_model_files(self, name):
        return name, "MDXC", name, str(MODELS / name), str(MODELS / name.replace(".ckpt", ".yaml"))


def load(name, frames):  # frames: how much it hears at a time, 512 samples each
    sep = Ours(log_level=logging.WARNING, model_file_dir=str(MODELS), mdxc_params={"segment_size": frames, "override_model_segment_size": True, "batch_size": 1, "overlap": 2, "pitch_shift": 0})
    sep.load_model(name)
    return sep.model_instance


def run(model, x, frames):  # with silence around it: the separator cuts off the end of a clip that is shorter than what it hears at a time
    pad = 512 * frames
    out = model._demix_mlx(np.pad(x, ((pad, pad), (0, 0))).T)
    return {k: np.asarray(v).reshape(2, -1).T[pad : pad + len(x)] for k, v in out.items()}


def main():
    if len(sys.argv) < 3:
        sys.exit("drumsep or instruments, then files. For example: kick,snare,toms,hh loop.wav")
    stems, files = sys.argv[1].split(","), [pathlib.Path(f) for f in sys.argv[2:]]
    MODELS.mkdir(parents=True, exist_ok=True)
    if sys.argv[1] in LISTED:
        name, folder = LISTED[sys.argv[1]]
        sep = Separator(model_file_dir=str(MODELS), output_dir=str(STEMS / folder), output_format="WAV")
        sep.load_model(name)
        for f in files:
            sep.separate(str(f))
        return
    audio = {}
    for f in files:
        x, rate = soundfile.read(f, dtype="float32", always_2d=True)
        if rate != RATE:
            sys.exit(f"{f}: {rate} Hz, and this only takes {RATE}")
        audio[f] = np.repeat(x, 2, 1) if x.shape[1] == 1 else x[:, :2]
    if sys.argv[1] == "drumsep":
        model = load(fetch("drumsep_5stems_mdx23c_jarredou", DRUMSEP + "drumsep_5stems_mdx23c_jarredou.ckpt", DRUMSEP + "config_mdx23c_drumsep2025.yaml"), 1024)  # 12 s, what it was trained on
        for f, x in audio.items():
            start = time.time()
            for stem, y in run(model, x, 1024).items():
                write("DrumSep 2025", f, stem, y)
            print(f"{f.stem}: {time.time() - start:.1f} s")
        return
    left = dict(audio)
    for stem in stems:
        model = load(fetch(f"bs_roformer_mega53_{stem}", f"{MVSEP}{stem}_mvsep.ckpt", f"{MVSEP}{stem}_mvsep_config.yaml"), 346)  # 4 s, as on the MPC; "roformer" tells the separator what it is
        for f, x in left.items():
            start = time.time()
            y = run(model, x, 346)[stem]
            left[f] = x - y
            write("MVSep", f, stem, y)
            print(f"{f.stem}: {stem} in {time.time() - start:.1f} s")
    for f, x in left.items():
        write("MVSep", f, "rest", x)


def write(model, f, stem, x):
    d = STEMS / model / f.stem
    d.mkdir(parents=True, exist_ok=True)
    soundfile.write(d / f"{stem}.wav", x, RATE, "FLOAT")


main()
