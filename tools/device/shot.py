# Turns drmgrab's output (Open MPC's tools/drmgrab.c) into a picture.  python tools/device/shot.py raw out.png   Needs Pillow.
import sys
from PIL import Image
raw = open(sys.argv[1], "rb").read()
hdr, px = raw.split(b"\n", 1)
w, h, p = map(int, hdr.split()[:3])
im = Image.frombuffer("RGBA", (w, h), px[: p * h], "raw", "BGRA", p, 1).convert("RGB")
(im.rotate(270, expand=True) if h > w else im).save(sys.argv[2])
