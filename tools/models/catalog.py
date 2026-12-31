# Writes service/catalog.json, the models steMPC offers.  python tools/models/catalog.py
# It asks Hugging Face for each file's size and checksum and pins the repository's current revision. Only models that
# BSRoformer.cpp can run are here. What each model puts out was taken from its author's config (instruments and
# target_instrument); check that for anything added, or the stems get the wrong names.
import collections, json, pathlib, re, urllib.request

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
LAIN, CHEN, SW = "lainlives/MelBand_BS_Roformers-GGUF", "chenmozhijin/BSRoformer-GGUF", "studio409/BSRoformer-SW-6Stem-GGUF"
NONE, NC = "none stated", "non-commercial"
LICENCE = {"Kimberley Jensen": "MIT", "anvuew": "GPL-3.0", "Sucial": NC + " (CC BY-NC-SA 4.0)"}
KINDS = {  # the engine's outputs, what is left of the sample after them, and what that is good for
    "vocals": (["Vocals"], "Music", "Vocals and music"),
    "music": (["Music"], "Vocals", "Music and vocals, tuned for the music"),
    "both": (["Vocals", "Music"], "", "Vocals and music, each modelled"),
    "lead": (["Lead"], "Backing", "Lead vocal, and everything else with backing vocals"),
    "lead2": (["Lead", "Backing"], "", "Lead vocal, and everything else with backing vocals"),
    "dry": (["Dry"], "Reverb", "Takes reverb off"),
    "echo": (["Dry"], "Echo", "Takes reverb and echo off"),
    "echo2": (["Dry", "Echo"], "", "Takes reverb and echo off"),
    "clean": (["Clean"], "Noise", "Takes noise off"),
    "crowd": (["Crowd"], "Music", "Takes crowd noise off live recordings"),
    "breath": (["Breath", "Voice"], "", "Takes breaths out of a vocal"),
    "duet": (["Male", "Female"], "", "Male and female voice"),
    "rhythm": (["Melody"], "Rhythm", "Drums and bass, and everything else"),
}
# id, name, author, kind, name of the file in LAIN
M = [
    ("kim", "Mel-Band Kim", "Kimberley Jensen", "vocals", "MelBand Roformer | Vocals by Kimberley Jensen"),
    ("gabox-bs-voc", "BS Vocals", "Gabox", "vocals", "BS Roformer | Vocals by Gabox"),
    ("viperx-1296", "ViperX 1296", "ViperX", "vocals", "BS-Roformer-Viperx-1296"),
    ("viperx-1297", "ViperX 1297", "ViperX", "vocals", "BS-Roformer-Viperx-1297"),
    ("viperx-1143", "ViperX 1143", "ViperX", "vocals", "Mel-Roformer-Viperx-1143"),
    ("kim-ft", "Kim FT", "unwa", "vocals", "MelBand Roformer Kim | FT by unwa"),
    ("kim-ft2", "Kim FT 2", "unwa", "vocals", "MelBand Roformer Kim | FT 2 by unwa"),
    ("kim-ft2b", "Kim FT 2 Bleedless", "unwa", "vocals", "MelBand Roformer Kim | FT 2 Bleedless by unwa"),
    ("kim-ft3", "Kim FT 3", "unwa", "vocals", "MelBand Roformer Kim | FT 3 by unwa"),
    ("syhft", "Kim SYHFT", "SYH99999", "vocals", "MelBand Roformer Kim | SYHFT by SYH99999"),
    ("aname-full", "Vocals Fullness", "Aname", "vocals", "MelBand Roformer | Vocals Fullness by Aname"),
    ("becruily-voc", "Vocals", "becruily", "vocals", "MelBand Roformer | Vocals by becruily"),
    ("gabox-voc", "Vocals", "Gabox", "vocals", "MelBand Roformer | Vocals by Gabox"),
    ("gabox-fv1", "Vocals FV1", "Gabox", "vocals", "MelBand Roformer | Vocals FV1 by Gabox"),
    ("gabox-fv2", "Vocals FV2", "Gabox", "vocals", "MelBand Roformer | Vocals FV2 by Gabox"),
    ("gabox-fv3", "Vocals FV3", "Gabox", "vocals", "MelBand Roformer | Vocals FV3 by Gabox"),
    ("gabox-fv4", "Vocals FV4", "Gabox", "vocals", "MelBand Roformer | Vocals FV4 by Gabox"),
    ("duality1", "Duality V1", "unwa", "both", "MelBand Roformer Kim | InstVoc Duality V1 by Unwa"),
    ("duality2", "Duality V2", "unwa", "both", "MelBand Roformer Kim | InstVoc Duality V2 by Unwa"),
    ("becruily-inst", "Instrumental", "becruily", "music", "MelBand Roformer | Instrumental by becruily"),
    ("unwa-v1", "Instrumental V1", "unwa", "music", "MelBand Roformer Kim | Inst V1 by Unwa"),
    ("unwa-v1p", "Instrumental V1 Plus", "unwa", "music", "MelBand Roformer Kim | Inst V1 Plus by Unwa"),
    ("unwa-v1e", "Instrumental V1e", "unwa", "music", "MelBand Roformer Kim | Inst V1 (E) by Unwa"),
    ("unwa-v1ep", "Instrumental V1e Plus", "unwa", "music", "MelBand Roformer Kim | Inst V1 (E) Plus by Unwa"),
    ("unwa-v2", "Instrumental V2", "unwa", "music", "MelBand Roformer Kim | Inst V2 by Unwa"),
    ("gabox-inst", "Instrumental", "Gabox", "music", "MelBand Roformer | Instrumental by Gabox"),
    ("gabox-inst2", "Instrumental 2", "Gabox", "music", "MelBand Roformer | Instrumental 2 by Gabox"),
    ("gabox-inst3", "Instrumental 3", "Gabox", "music", "MelBand Roformer | Instrumental 3 by Gabox"),
    ("gabox-bl1", "Inst. Bleedless V1", "Gabox", "music", "MelBand Roformer | Instrumental Bleedless V1 by Gabox"),
    ("gabox-bl2", "Inst. Bleedless V2", "Gabox", "music", "MelBand Roformer | Instrumental Bleedless V2 by Gabox"),
    ("gabox-bl3", "Inst. Bleedless V3", "Gabox", "music", "MelBand Roformer | Instrumental Bleedless V3 by Gabox"),
    ("gabox-fu1", "Inst. Fullness V1", "Gabox", "music", "MelBand Roformer | Instrumental Fullness V1 by Gabox"),
    ("gabox-fu2", "Inst. Fullness V2", "Gabox", "music", "MelBand Roformer | Instrumental Fullness V2 by Gabox"),
    ("gabox-fu3", "Inst. Fullness V3", "Gabox", "music", "MelBand Roformer | Instrumental Fullness V3 by Gabox"),
    ("gabox-v6n", "Instrumental V6N", "Gabox", "music", "MelBand Roformer | INSTV6N by Gabox"),
    ("gabox-v7", "Instrumental V7", "Gabox", "music", "MelBand Roformer | INSTV7 by Gabox"),
    ("gabox-v8n", "Instrumental V8N", "Gabox", "music", "MelBand Roformer | INSTV8N by Gabox"),
    ("gabox-fvx", "Instrumental FVX", "Gabox", "music", "MelBand Roformer | FVX by Gabox"),
    ("kar-aufr33", "Karaoke", "aufr33 & ViperX", "lead", "Mel-Roformer-Karaoke-Aufr33-Viperx"),
    ("kar-gabox", "Karaoke", "Gabox", "lead", "MelBand Roformer | Karaoke by Gabox"),
    ("kar-becruily", "Karaoke", "becruily", "lead2", "MelBand Roformer | Karaoke by becruily"),
    ("dereverb", "De-Reverb", "anvuew", "dry", "BS-Roformer-De-Reverb"),
    ("dereverb-less", "De-Reverb Gentle", "anvuew", "dry", "MelBand Roformer | De-Reverb Less Aggressive by anvuew"),
    ("dereverb-mono", "De-Reverb Mono", "anvuew", "dry", "MelBand Roformer | De-Reverb Mono by anvuew"),
    ("dereverb-big", "De-Reverb Big", "Sucial", "dry", "MelBand Roformer | De-Reverb Big by Sucial"),
    ("dereverb-sbig", "De-Reverb Super Big", "Sucial", "dry", "MelBand Roformer | De-Reverb Super Big by Sucial"),
    ("deecho", "De-Reverb-Echo", "Sucial", "echo2", "MelBand Roformer | De-Reverb-Echo by Sucial"),
    ("deecho2", "De-Reverb-Echo V2", "Sucial", "echo", "MelBand Roformer | De-Reverb-Echo V2 by Sucial"),
    ("deecho-fused", "De-Reverb-Echo Fused", "Sucial", "echo", "MelBand Roformer | De-Reverb-Echo Fused by Sucial"),
    ("denoise", "Denoise", "aufr33", "clean", "Mel-Roformer-Denoise-Aufr33"),
    ("denoise-aggr", "Denoise Strong", "aufr33", "clean", "Mel-Roformer-Denoise-Aufr33-Aggr"),
    ("debleed", "Denoise-Debleed", "Gabox", "clean", "MelBand Roformer | Denoise-Debleed by Gabox"),
    ("crowd", "Crowd", "aufr33 & ViperX", "crowd", "Mel-Roformer-Crowd-Aufr33-Viperx"),
    ("breath", "Aspiration", "Sucial", "breath", "MelBand Roformer | Aspiration by Sucial"),
    ("breath-less", "Aspiration Gentle", "Sucial", "breath", "MelBand Roformer | Aspiration Less Aggressive by Sucial"),
    ("duet-sucial", "Male-Female", "Sucial", "duet", "BS Roformer | Chorus Male-Female by Sucial"),
    ("duet-aufr33", "Male-Female", "aufr33", "duet", "BS Roformer | Male-Female by aufr33"),
    ("viperx-1053", "ViperX 1053", "ViperX", "rhythm", "BS-Roformer-Viperx-1053"),
]
# The ones to choose from, and what each is good for ("" to say what it does). The scores are the ones published with python-audio-separator.
# The rest stay in the file, marked old: they aren't offered, but whoever has one can go on using it.
OFFERED = {
    "sw6": "", "viperx-1053": "Drums and bass together, apart from the rest",
    "kim": "Best published vocal score", "anvuew": "Vocals and music, the smallest download", "gabox-bs-voc": "Best published score for the music without vocals",
    "kar-gabox": "Lead vocal apart from the backing vocals", "duet-aufr33": "Splits a duet into its two voices",
    "dereverb": "", "deecho2": "", "denoise": "", "crowd": "Takes the audience off live recordings",
}
GROUPS = {"instruments": {"", "rhythm"}, "vocals": {"vocals", "both", "music", "lead", "lead2", "duet"}, "cleanup": {"dry", "echo", "echo2", "clean", "crowd", "breath"}}


def entry(id, name, by, kind, repo, file, licence=None, **more):
    stems, rest, about = KINDS.get(kind, ([], "", ""))
    return dict(id=id, name=name, by=by, repo=repo, file=file, stems=stems, rest=rest, about=about, licence=licence or LICENCE.get(by, NONE), **more)


L = [
    dict(entry("sw6", "BS-RoFormer SW", "", "", SW, "bs_roformer_sw_6stem-F16.gguf"), stems=["Bass", "Drums", "Other", "Vocals", "Guitar", "Piano"],
         about="Drums, bass, vocals, guitar, piano, other", local="bs_roformer_sw_6stem-F16.gguf"),
    entry("anvuew", "BS-RoFormer Vocals", "anvuew", "vocals", CHEN, "anvuew/BS-RoFormer/BSRoformer-anvuew-FP16.gguf"),
    entry("deux", "Mel-Band Deux", "becruily", "both", CHEN, "becruily/mel-band-roformer-deux/becruily_deux-FP16.gguf", NC + " (CC BY-NC 4.0)"),
    entry("gabox-fv6", "Vocals FV6", "Gabox", "vocals", CHEN, "GaboxR67/MelBandRoformers/melbandroformers/vocals/voc_fv6-FP16.gguf"),
] + [entry(i, n, by, k, LAIN, f"{f}/{f}-bf16.gguf") for i, n, by, k, f in M]
order = {"": 0, "vocals": 1, "both": 2, "music": 3, "lead": 4, "lead2": 4}
kind = {tuple(v[0] + [v[1]]): k for k, v in KINDS.items()}
L.sort(key=lambda m: (order.get(kind.get(tuple(m["stems"] + [m["rest"]]), ""), 5)))

info = {}
for r in (SW, CHEN, LAIN):
    q = urllib.request.Request(f"https://huggingface.co/api/models/{r}?blobs=true", headers={"User-Agent": "stempc"})
    info[r] = json.load(urllib.request.urlopen(q, timeout=30))
for m in L:
    d = info[m["repo"]]
    f = next(s for s in d["siblings"] if s["rfilename"] == m["file"])
    m.update(rev=d["sha"], size=f["size"], sha256=f["lfs"]["sha256"])
    m["group"] = next(g for g, kinds in GROUPS.items() if kind.get(tuple(m["stems"] + [m["rest"]]), "") in kinds)
    m["about"] = OFFERED.get(m["id"]) or m["about"]
    if m["id"] not in OFFERED:
        m["old"] = True
names = collections.Counter(m["name"] for m in L)
for m in L:
    if names[m["name"]] > 1:
        m["name"] += " by " + m["by"]
assert len({m["name"] for m in L}) == len(L)
assert len({m["id"] for m in L}) == len(L) and all(re.fullmatch(r"[a-z0-9-]+", m["id"]) for m in L)
(ROOT / "service/catalog.json").write_text("[\n" + ",\n".join(json.dumps(m, ensure_ascii=False) for m in L) + "\n]\n")

assert OFFERED.keys() <= {m["id"] for m in L}
for g in GROUPS:
    print(g + ":", ", ".join(m["name"] for m in L if m["group"] == g and "old" not in m))
