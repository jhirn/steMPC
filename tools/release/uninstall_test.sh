#!/bin/sh
# Models must survive an update and be gone after an uninstall. Run in a container: sh uninstall_test.sh <release zip>
set -eu
T=$(mktemp -d); cd "$T"; python3 -m zipfile -e "$1" .; cd steMPC-*/
export MPC_INSTALL_TEST=1 MPC_SETTINGS="$T/set/MPC/MPC.settings" STEMPC_ROOTS="$T/nvme" STEMPC_MEDIA="$T/media"
mkdir -p "$T/set/MPC" "$T/synths" "$T/media/My Card/steMPC Models" "$T/media/Other/steMPC Models" "$T/nvme/MPC Documents/Devices/steMPC" "$T/nvme/Samples/steMPC"
printf '<?xml version="1.0" encoding="UTF-8"?>\n\n<PROPERTIES>\n  <VALUE name="pluginList-arm-64bit">\n    <KNOWNPLUGINS/>\n  </VALUE>\n</PROPERTIES>\n' > "$MPC_SETTINGS"
P="$T/synths/jhirn - VST - steMPC"
sh install.sh -y -n -t "$T/synths" >/dev/null
mkdir -p "$P/models"; echo m > "$P/models/a.gguf"; echo s > "$P/models/settings"
echo m > "$T/media/My Card/steMPC Models/bs_roformer_sw_6stem-F16.gguf"; echo m > "$T/media/My Card/steMPC Models/kim.gguf.part"; echo m > "$T/media/My Card/steMPC Models/kim-8bit.gguf.gen1"
echo mine > "$T/media/Other/steMPC Models/My own.gguf"; echo m > "$T/media/Other/steMPC Models/denoise-8bit.gguf"
for f in stempc.lua stempc.ini pool-job; do echo x > "$T/nvme/MPC Documents/Devices/steMPC/$f"; done
echo stem > "$T/nvme/Samples/steMPC/x.wav"
sh install.sh -y -n -t "$T/synths" >/dev/null
fail() { echo "FAIL: $1"; find "$T" -not -path "$T/steMPC-*"; exit 1; }
[ "$(cat "$P/models/a.gguf")$(cat "$P/models/settings")" = ms ] && [ -f "$T/media/My Card/steMPC Models/bs_roformer_sw_6stem-F16.gguf" ] || fail "an update lost a model"
sh uninstall.sh -y -n -t "$T/synths"
[ ! -e "$P" ] || fail "the plugin's folder is still there"
[ ! -e "$T/media/My Card/steMPC Models" ] || fail "models on a drive are still there"
[ ! -e "$T/nvme/MPC Documents/Devices/steMPC" ] || fail "the controller script is still there"
[ ! -e "$T/media/Other/steMPC Models/denoise-8bit.gguf" ] && [ -f "$T/media/Other/steMPC Models/My own.gguf" ] && [ -f "$T/nvme/Samples/steMPC/x.wav" ] || fail "the user's own files"
! grep -q 53744d70 "$MPC_SETTINGS" || fail "still in the plugin list"
echo "OK: models survive an update and go with an uninstall"
