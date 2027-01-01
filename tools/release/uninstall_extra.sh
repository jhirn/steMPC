
# steMPC's own: what it put outside its folder. Stems in Samples/steMPC are the user's and stay.
if [ -z "$MPC_INSTALL_TEST" ]; then systemctl stop stempc 2>/dev/null || true; fi
for r in ${STEMPC_ROOTS:-/nvme /storage /data/UserData /sdcard}; do
    D="$r/MPC Documents/Devices/steMPC"
    if [ -d "$D" ]; then rm -f "$D/stempc.lua" "$D/stempc.ini" "$D/pool-job"; rmdir "$D" 2>/dev/null || true; fi
done
# finish_zip.py puts the file names of the models in the list here. Models the user added stay on their drive.
MODELS='@MODELS@'
for r in "${STEMPC_MEDIA:-/media}"/* /nvme; do # models on a drive chosen for downloads
    D="$r/steMPC Models"
    if [ -d "$D" ]; then
        for m in $MODELS; do rm -f "$D/$m" "$D/$m.part" "$D/$m.gen1" "$D/$m.new"; done
        rmdir "$D" 2>/dev/null || true
    fi
done
sync
echo "Removed the downloaded models and the controller script."
