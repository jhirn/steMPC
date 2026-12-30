# Draws the screen's pictures: rows, the divider, progress bars and scroll bars. Needs Pillow and resvg-py.
import io

import resvg_py
from PIL import Image, ImageDraw


def svg(name, w, h, body):
    open(name, "w").write(f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}">{body}</svg>\n')


def box(w, h, fill, r=6):
    return f'<rect width="{w}" height="{h}" rx="{r}" fill="{fill}"/>'


for name, w, h in (("row1", 792, 66), ("row2", 1206, 76)):
    svg(name + ".svg", w, h, f'<rect y="{h - 1}" width="{w}" height="1" fill="#4a4b53"/>')
    svg(name + "_on.svg", w, h, box(w, h, "#464a5e") + f'<rect y="8" width="6" height="{h - 16}" rx="3" fill="#c7cce0"/>')
for name, w in (("line2", 1232),):
    svg(name + ".svg", w, 2, f'<rect width="{w}" height="2" fill="#35363d"/>')
SPEAKER = '<g transform="translate(24 17)" fill="none" stroke="#f2f2f4" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M11 5 6 9H2v6h4l5 4z" fill="#f2f2f4"/><path d="M15.5 8.5a5 5 0 0 1 0 7"/><path d="M19 5a10 10 0 0 1 0 14"/></g>'
svg("aud.svg", 210, 58, box(210, 58, "#2a2b31", 6) + SPEAKER)
svg("aud_on.svg", 210, 58, box(210, 58, "#5b6180", 6) + SPEAKER)
MERGE = '<g transform="translate(24 17)" fill="none" stroke="#f2f2f4" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="m8 6 4-4 4 4"/><path d="M12 2v10.3a4 4 0 0 1-1.172 2.872L4 22"/><path d="m20 22-5-5"/></g>'
svg("mrg.svg", 180, 58, box(180, 58, "#2a2b31", 6) + MERGE)
svg("mrg_on.svg", 180, 58, box(180, 58, "#5b6180", 6) + MERGE)
REMOVE = '<g transform="translate(24 17)" fill="none" stroke="#f2f2f4" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="10"/><path d="M8 12h8"/></g>'
svg("del.svg", 190, 58, box(190, 58, "#2a2b31", 6) + REMOVE)
svg("del_on.svg", 190, 58, box(190, 58, "#5b6180", 6) + REMOVE)
svg("group.svg", 190, 58, box(190, 58, "#2a2b31", 6))
svg("group_on.svg", 190, 58, box(190, 58, "#5b6180", 6))
svg("store.svg", 262, 94, box(262, 94, "#2a2b31", 6))
svg("card.svg", 388, 182, box(388, 182, "#2a2b31", 8))
svg("off.svg", 388, 106, box(388, 106, "#2a2b31", 8))
svg("selected.svg", 376, 104, box(376, 104, "#c7cce0", 8))

# The stems' pictures: Lucide's (ISC licence, icons.LICENSE), and a bass clef and two notes in their manner.
ICONS = {
    "drums": '<path d="m2 2 8 8"/><path d="m22 2-8 8"/><ellipse cx="12" cy="9" rx="10" ry="5"/><path d="M7 13.4v7.9"/><path d="M12 14v8"/><path d="M17 13.4v7.9"/><path d="M2 9v8a10 5 0 0 0 20 0V9"/>',
    "bass": '<circle cx="7.5" cy="9" r="1.6" fill="COLOR"/><path d="M6 8.5C6 5 8.3 3 11.3 3c3.4 0 5.4 2.4 5.4 6 0 6-5 9.6-11.7 12"/><circle cx="20.5" cy="6.5" r=".6" fill="COLOR"/><circle cx="20.5" cy="11.5" r=".6" fill="COLOR"/>',
    "vocals": '<path d="m11 7.601-5.994 8.19a1 1 0 0 0 .1 1.298l.817.818a1 1 0 0 0 1.314.087L15.09 12"/><path d="M16.5 21.174C15.5 20.5 14.372 20 13 20c-2.058 0-3.928 2.356-6 2s-2.775-3.369-1.5-4.5"/><circle cx="16" cy="7" r="5"/>',
    "guitar": '<path d="m11.9 12.1 4.514-4.514"/><path d="M20.1 2.3a1 1 0 0 0-1.4 0l-1.114 1.114A2 2 0 0 0 17 4.828v1.344a2 2 0 0 1-.586 1.414A2 2 0 0 1 17.828 7h1.344a2 2 0 0 0 1.414-.586L21.7 5.3a1 1 0 0 0 0-1.4z"/><path d="m6 16 2 2"/><path d="M8.23 9.85A3 3 0 0 1 11 8a5 5 0 0 1 5 5 3 3 0 0 1-1.85 2.77l-.92.38A2 2 0 0 0 12 18a4 4 0 0 1-4 4 6 6 0 0 1-6-6 4 4 0 0 1 4-4 2 2 0 0 0 1.85-1.23z"/>',
    "piano": '<rect x="2.5" y="4" width="19" height="16" rx="2"/><path d="M8.8 13v7"/><path d="M15.2 13v7"/><path d="M7.4 4v9h2.8V4" fill="COLOR"/><path d="M13.8 4v9h2.8V4" fill="COLOR"/>',
    "music": '<path d="M9 18V5l12-2v13"/><circle cx="6" cy="18" r="3"/><circle cx="18" cy="16" r="3"/>',
    "other": '<path d="M2 10v3"/><path d="M6 6v11"/><path d="M10 3v18"/><path d="M14 8v7"/><path d="M18 5v13"/><path d="M22 10v3"/>',
    "melody": '<circle cx="8" cy="18" r="4"/><path d="M12 18V2l7 4"/>',
    "rhythm": '<path d="M8.5 3h5l4.5 18H4z"/><path d="M5.3 16h11.4"/><path d="m11 16 9-11"/>',
    "lead": '<rect x="9" y="2" width="6" height="12" rx="3"/><path d="M19 10v1a7 7 0 0 1-14 0v-1"/><path d="M12 18v4"/><path d="M8 22h8"/>',
    "backing": '<rect x="4" y="4" width="5" height="9" rx="2.5"/><path d="M1.8 10a4.7 4.7 0 0 0 9.4 0"/><path d="M6.5 14.7V20"/><rect x="15" y="4" width="5" height="9" rx="2.5"/><path d="M12.8 10a4.7 4.7 0 0 0 9.4 0"/><path d="M17.5 14.7V20"/>',
    "male": '<circle cx="10" cy="14" r="6"/><path d="m14.3 9.7 6.7-6.7"/><path d="M15 3h6v6"/>',
    "female": '<circle cx="12" cy="8.5" r="6"/><path d="M12 14.5V22"/><path d="M8.5 18.5h7"/>',
    "voice": '<path d="M21 15a2 2 0 0 1-2 2H8l-5 4V5a2 2 0 0 1 2-2h14a2 2 0 0 1 2 2z"/><path d="M8 10h8"/>',
    "breath": '<path d="M12.8 19.6A2 2 0 1 0 14 16H2"/><path d="M17.5 8a2.5 2.5 0 1 1 2 4H2"/><path d="M9.8 4.4A2 2 0 1 1 11 8H2"/>',
    "dry": '<path d="M8.6 7.4 12 3l5 6.4a7.5 7.5 0 0 1 1.4 5.8"/><path d="M6.8 9.8a7.5 7.5 0 0 0 9.9 10.4"/><path d="m3 3 18 18"/>',
    "reverb": '<circle cx="4.5" cy="12" r="1.8" fill="COLOR"/><path d="M9 8a6 6 0 0 1 0 8"/><path d="M13.2 5a11 11 0 0 1 0 14"/><path d="M17.6 2.5a16 16 0 0 1 0 19"/>',
    "echo": '<path d="M4 3v18"/><path d="M10 6.5v11"/><path d="M15.5 9.3v5.4"/><path d="M20.5 11.3v1.4"/>',
    "clean": '<path d="m10.5 4 2.2 6.3 6.3 2.2-6.3 2.2-2.2 6.3-2.2-6.3L2 12.5l6.3-2.2z"/><path d="M19.5 2v5"/><path d="M17 4.5h5"/>',
    "noise": '<path d="m1.5 12 2-4 2 10L8 4l2.5 17L13 3l2.5 15L18 7l2 8 2.5-3"/>',
    "crowd": '<circle cx="12" cy="7.5" r="3.2"/><path d="M6.5 21v-2.500a5.500 5.500 0 0 1 11 0V21"/><circle cx="4.500" cy="10" r="2"/><path d="M1.500 18v-.5a3 3 0 0 1 2.500-3"/><circle cx="19.500" cy="10" r="2"/><path d="M22.500 18v-.5a3 3 0 0 0-2.500-3"/>',
}
for name, size, colors in (("icons.png", 48, ("#6d707c", "#f2f2f4")), ("tags.png", 36, ("#c7cce0", "#c7cce0"))):
    im = Image.new("RGBA", (size, size * (2 * len(ICONS) + 1)), (0, 0, 0, 0))
    for k, body in enumerate(ICONS.values()):
        for on, color in enumerate(colors):
            art = f'<svg xmlns="http://www.w3.org/2000/svg" width="{size}" height="{size}" viewBox="-1 -1 26 26" fill="none" stroke="{color}" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">{body.replace("COLOR", color)}</svg>'
            png = resvg_py.svg_to_bytes(svg_string=art)
            im.paste(Image.open(io.BytesIO(bytes(png))), (0, size * (2 * k + 1 + on)))
    im.save(name)
N = 61
for name, W in (("strip.png", 348), ("strip2.png", 376)):
    H = 14
    im = Image.new("RGBA", (W, H * N), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    for i in range(N):
        y = i * H
        d.rounded_rectangle((0, y, W - 1, y + H - 1), 7, fill="#35363d")
        w = (W - 1) * i // (N - 1)
        if w > 13:
            d.rounded_rectangle((0, y, w, y + H - 1), 7, fill="#c7cce0")
    im.save(name)
W, N, T = 8, 28, 90  # frame 0 is empty: the list fits
for name, H in (("bar.png", 436), ("bar2.png", 356)):
    im = Image.new("RGBA", (W, H * N), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    for i in range(1, N):
        y = i * H
        d.rounded_rectangle((0, y, W - 1, y + H - 1), 4, fill="#27282d")
        t = y + (H - T) * (i - 1) // (N - 2)
        d.rounded_rectangle((0, t, W - 1, t + T - 1), 4, fill="#8d91a3")
    im.save(name)
# The arrows: which way a list is sorted, and whether a sample's stems are shown. Drawn large, then made smaller.
for name, size, color, shapes in (("arrow.png", 18, "#c7cce0", ("M4 15 12 7l8 8", "M4 9l8 8 8-8")), ("fold.png", 24, "#c7cce0", ("M9 5l7 7-7 7", "M5 9l7 7 7-7"))):
    im = Image.new("RGBA", (size, size * 3), (0, 0, 0, 0))
    for i, path in enumerate(shapes):
        art = f'<svg xmlns="http://www.w3.org/2000/svg" width="{size}" height="{size}" viewBox="0 0 24 24" fill="none" stroke="{color}" stroke-width="2.8" stroke-linecap="round" stroke-linejoin="round"><path d="{path}"/></svg>'
        im.paste(Image.open(io.BytesIO(bytes(resvg_py.svg_to_bytes(svg_string=art)))), (0, size * (i + 1)))
    im.save(name)
# While merging: the box to pick a stem with (nothing, empty, ticked), and a shade over a row that can't be picked.
im = Image.new("RGBA", (28, 28 * 3), (0, 0, 0, 0))
for i, (fill, line, tick) in enumerate((("none", "#8d91a3", ""), ("#c7cce0", "#c7cce0", '<path d="m7.500 14.500 4.500 4.500 9-10" fill="none" stroke="#1c1c20" stroke-width="3" stroke-linecap="round" stroke-linejoin="round"/>'))):
    art = f'<svg xmlns="http://www.w3.org/2000/svg" width="28" height="28"><rect x="2" y="2" width="24" height="24" rx="6" fill="{fill}" stroke="{line}" stroke-width="2"/>{tick}</svg>'
    im.paste(Image.open(io.BytesIO(bytes(resvg_py.svg_to_bytes(svg_string=art)))), (0, 28 * (i + 1)))
im.save("check.png")
N = 14  # only the last is used, but MPC takes a strip that is wider than high for one with its frames side by side
im = Image.new("RGBA", (792, 66 * N), (0, 0, 0, 0))
ImageDraw.Draw(im).rectangle((0, 66 * (N - 1), 791, 66 * N - 2), fill=(28, 28, 32, 170))
im.save("shade.png")
# The box of a stem's switch: nothing where the model has no such stem, off, on.
W, H = 190, 116
im = Image.new("RGBA", (W, H * 3), (0, 0, 0, 0))
d = ImageDraw.Draw(im)
d.rounded_rectangle((0, H, W - 1, 2 * H - 1), 8, outline="#3c3d45", width=2)
d.rounded_rectangle((0, 2 * H, W - 1, 3 * H - 1), 8, fill="#464a5e")
im.save("opt.png")
# A model's button in the list: nothing, selected, select, get, busy.
W, H = 150, 46
im = Image.new("RGBA", (W, H * 5), (0, 0, 0, 0))
for i, (fill, line) in enumerate((("#2e8b57", "#2e8b57"), ("#3c3d45", "#5a5c68"), ("none", "#7f8398"), ("#2a2b31", "#2a2b31"))):
    art = f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}"><rect x="1" y="1" width="{W - 2}" height="{H - 2}" rx="8" fill="{fill}" stroke="{line}" stroke-width="2"/></svg>'
    im.paste(Image.open(io.BytesIO(bytes(resvg_py.svg_to_bytes(svg_string=art)))), (0, H * (i + 1)))
im.save("pills.png")
