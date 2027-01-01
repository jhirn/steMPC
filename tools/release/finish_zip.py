"""Finish a release zip made by Open MPC's release.py: LICENSE goes to its top level, and its uninstaller removes the models too.

Open MPC keeps a plugin's own data (--user-data) through updates and through an uninstall. The first is wanted here, the second isn't.

usage: python tools/release/finish_zip.py build/dist/steMPC-<version>-mpc-aarch64.zip
"""
import hashlib
import json
import os
import sys
import zipfile

path = sys.argv[1]
with zipfile.ZipFile(path) as z:
    files = [(i, z.read(i)) for i in z.infolist()]
root = files[0][0].filename.split("/")[0]
data = {i.filename[len(root) + 1:]: b for i, b in files}
info = {i.filename[len(root) + 1:]: i for i, _ in files}
assert "LICENSE" not in data, "already there"


def replace(name, old, new):
    assert data[name].count(old) == 1, (name, old)
    data[name] = data[name].replace(old, new)


replace("uninstall.sh", b"USER_DATA='models'", b"USER_DATA=''")
names = sorted({n for m in json.load(open("service/catalog.json")) for n in (m["id"] + ".gguf", m["id"] + "-8bit.gguf", m.get("local") or m["id"] + ".gguf")})
assert not any(" " in n or "'" in n for n in names), names
data["uninstall.sh"] += open("tools/release/uninstall_extra.sh", "rb").read().replace(b"@MODELS@", " ".join(names).encode())
replace("INSTALL.md", b"when you upgrade and uninstall, and moves", b"when you upgrade, and moves")
replace("INSTALL.md", b"Files you added yourself are kept.", b"The models you downloaded go too, wherever they are stored. Your stems, and models you added to a drive yourself, are kept.")
data["LICENSE"] = open("LICENSE", "rb").read()
sums = info["SHA256SUMS"]
new = info["LICENSE"] = zipfile.ZipInfo(root + "/LICENSE", sums.date_time)  # the same date as the rest: a rebuild gives the same zip
new.external_attr, new.create_system, new.compress_type = sums.external_attr, sums.create_system, sums.compress_type

lines = [l.split("  ", 1)[1] for l in data["SHA256SUMS"].decode().splitlines()] + ["LICENSE"]
data["SHA256SUMS"] = "".join("%s  %s\n" % (hashlib.sha256(data[n]).hexdigest(), n) for n in lines).encode()
with zipfile.ZipFile(path + ".new", "w", zipfile.ZIP_DEFLATED) as z:
    for name, b in data.items():
        z.writestr(info[name], b)
os.replace(path + ".new", path)
