# Makes a built skin's invisible sliders into rows to tap and to drag: python plugin/touch_rows.py "<skin folder>/Plugin Skins"
# Open MPC's screen builder has no such control. Each slider_v of the layout keeps only its touch part: a filmstrip that shows
# nothing, turned by dragging, on a component that also switches when it is touched. The two are parameters of their own (mtap_3,
# mdrag): touching sets a parameter to its end, so a drag of the same one would have nowhere to go. See tap() in plugin/engine.c.
import json, pathlib, re, struct, sys, zlib


def empty_png(w, h):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) + \
        chunk(b"IDAT", zlib.compress(bytes((w * 4 + 1) * h), 9)) + chunk(b"IEND", b"")


skin = pathlib.Path(sys.argv[1])
params = [p["key"] for p in json.loads((pathlib.Path(__file__).resolve().parent / "params.json").read_text())["params"]]
path = skin / "TUI.json"
tui = json.loads(path.read_text())
TALL = 20  # MPC turns a value by 1 / the control's height for a pixel: 20 rows of travel, to have enough for the whole screen
sizes, unused = {}, set()


def walk(o):
    if isinstance(o, dict):
        yield o
        for v in o.values():
            yield from walk(v)
    elif isinstance(o, list):
        for v in o:
            yield from walk(v)


for d in walk(tui):
    key = d.get("key", "")
    if not (isinstance(key, str) and key.startswith("shSlider_v_") and isinstance(d.get("value"), dict)):
        continue
    w, h = map(int, re.match(r"shSlider_v_(\d+)x(\d+)", key).groups())
    c = d["value"]
    first = next(a for a in c["actions"] if a["onAction"] == "Mouse Down")
    first["handler"] = "Toggle Switch"
    c["actions"] = [first]
    keep = [x for x in c["componentsData"] if x["componentData"]["type"] == "Knob"]
    for x in keep:
        k = x["componentData"]["data"]
        unused.add(k["filmStrip"])
        k["handleName"] = "Text"
        k["filmStrip"], k["numFrames"] = f"sh_touch_{w}x{h}.png", 2
        x["bounds"]["bounds"] = f"0 0 {w} {h * TALL}"
    c["componentsData"] = keep
    sizes[key] = (w, h)
for w, h in set(sizes.values()):
    (skin / f"sh_touch_{w}x{h}.png").write_bytes(empty_png(w, h * 2))
n = 0
for d in list(walk(tui)):
    key = d.get("componentData", {}).get("type") if isinstance(d.get("componentData"), dict) else None
    if key not in sizes:
        continue
    x, y, bw, _ = map(int, d["bounds"]["bounds"].split())
    w, h = sizes[key]  # the builder makes a narrow one wider, around the same middle; what it adds in height is below
    d["bounds"]["bounds"] = "%d %d %d %d" % (x + (bw - w) // 2, y, w, h)
    m = d["handle remapping"]["map"]
    tap = params[int(m[0]["value"].split()[-1])]
    m.append({"key": "Text", "value": "Parameter %d" % params.index({"m": "mdrag", "p": "pdrag", "o": "odrag", "r": "rdrag"}[tap[0]])})
    n += 1
path.write_text(json.dumps(tui, separators=(",", ":")))
for f in unused:
    (skin / f).unlink(missing_ok=True)
print(len(sizes), "kinds of rows,", n, "rows to touch")
assert n >= 15
