#!/bin/sh
# Try a change on a development MPC in seconds: no tests, no package, no restart of MPC. Only what changed is built and copied;
# then steMPC is taken off the track and put back, which makes MPC load it anew, and a picture goes to tmp/look.png.
#   tools/device/look.sh root@<address> [x y]...    touches before the picture, in screen pixels
# Needs steMPC's screen open (insert 1 of the only track, steMPC last in the plugin list), and on the MPC in
# /data/stempc-install: touch (tools/device/touch.c) and drmgrab (Open MPC's tools/drmgrab.c).
set -eu
cd "$(dirname "$0")/../.."
M=$1; shift
N="jhirn - VST - steMPC"; D="/nvme/VST2 Plugins/$N"
GRAB='./drmgrab /dev/dri/card0 2>/dev/null || ./drmgrab /dev/dri/card1 2>/dev/null'
newer() { [ ! -e "$1" ] || [ -n "$(find "$2" -maxdepth 1 -type f -newer "$1" $3 | head -n 1)" ]; }
# Someone may be using it: touch nothing unless steMPC's screen is open.
mine() {
  ssh "$M" 'cd /data/stempc-install; ./drmgrab /dev/dri/card0 2>/dev/null || ./drmgrab /dev/dri/card1 2>/dev/null' >tmp/look.raw
  uv run -q --with pillow python tools/device/shot.py tmp/look.raw tmp/look.png
  uv run -q --with pillow python -c "
from PIL import Image, ImageChops
a, b = Image.open('tmp/look.png').convert('RGB').crop((100, 35, 225, 75)), Image.open('tools/device/look_title.png').convert('RGB')
raise SystemExit(max(m for _, m in ImageChops.difference(a, b).getextrema()) > 40)" || { echo "steMPC's screen isn't open: nothing touched. See tmp/look.png"; exit 1; }
}
[ -n "${LOST:-}" ] || mine   # LOST=1: it is off the track already, after a run that went wrong
F=
if newer build/gen2/stemmerd service "-name *.go"; then mise run build:service >tmp/look.log 2>&1 || { cat tmp/look.log; exit 1; }; F=service; fi
if newer plugin/build/aarch64/stempc.so plugin "-name *.c" || newer plugin/build/aarch64/stempc.so plugin "-name params.json"; then
  mise run build:plugin >tmp/look.log 2>&1 || { tail -20 tmp/look.log; exit 1; }
else
  docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp -v "$PWD":/w -v "$(tools/openmpc.sh)":/mv:ro -w /w mpc-vst-html-art \
    python3 /mv/tools/gen_vst.py plugin/vst.json >tmp/look.log 2>&1 || { tail -20 tmp/look.log; exit 1; }
  python3 plugin/touch_rows.py "plugin/build/skin/$N/Plugin Skins" >>tmp/look.log
fi
[ -n "${LOST:-}" ] || mine; cp tmp/look.png tmp/look_before.png; sleep 3; [ -n "${LOST:-}" ] || mine
cmp -s tmp/look.png tmp/look_before.png || { echo "The screen is changing, someone is using it: nothing touched."; exit 1; }
{
  mkdir -p tmp/look; rm -f tmp/look/*; cp plugin/build/aarch64/stempc.so tmp/look/
  [ "$F" != service ] || cp build/gen2/stemmerd tmp/look/
  COPYFILE_DISABLE=1 tar -cf - -C tmp/look . -C "../../plugin/build/skin/$N" "Plugin Skins"
} | ssh "$M" "set -e; mkdir -p '$D/.new'; tar -C '$D/.new' -xof -; cd '$D'; mv -f '.new/Plugin Skins/'* 'Plugin Skins/'; mv -f .new/stempc.so .
if [ -e .new/stemmerd ]; then systemctl stop stempc || true; mv -f .new/stemmerd .; systemd-run -q --collect --unit=stempc '$D/stemmerd'; fi
rm -r .new; cd /data/stempc-install
t() { ./touch \$1 \$2 \${3:-} \${4:-} \${5:-} >/dev/null; }
[ -n "${LOST:-}" ] || { t 455 55; sleep 0.8; }   # off the track; MPC goes back to the screen it was on before
$GRAB" >tmp/look.raw
uv run -q --with pillow python tools/device/shot.py tmp/look.raw tmp/look.png
where=$(uv run -q --with pillow python -c "
from PIL import Image
i = Image.open('tmp/look.png').convert('RGB')
r, g, b = i.getpixel((100, 90))
print('mixer' if g > 200 and r < 60 else 'browser' if i.getpixel((40, 741))[0] > 180 or i.getpixel((640, 200))[0] < 70 else 'lost')")
case $where in
mixer) go="" ;;
browser) go="t 3 400 220 400 250; sleep 0.7; t 115 700; sleep 1; t 745 770; sleep 0.6" ;;   # side drawer, TRACK MIXER, EFFECTS
*) echo "Don't know this screen, stopped. See tmp/look.png"; exit 1 ;;
esac
ssh "$M" "cd /data/stempc-install; t() { ./touch \$1 \$2 \${3:-} \${4:-} \${5:-} >/dev/null; }
$go
t 80 368; sleep 0.8; for i in 1 2 3; do t 600 690 600 120 160; sleep 0.3; done
t 600 693; sleep 0.4; t 958 770; sleep 1; t 80 368; sleep 1.2
set -- $*; while [ \$# -gt 1 ]; do t \$1 \$2; sleep 0.8; shift 2; done
$GRAB" >tmp/look.raw
uv run -q --with pillow python tools/device/shot.py tmp/look.raw tmp/look.png
