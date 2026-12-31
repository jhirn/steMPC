#!/bin/sh
# Install build/dist's package on a development MPC over SSH and restart MPC once, with the controller script already in place.
# Usage: tools/device/deploy.sh root@<address>
set -eu
cd "$(dirname "$0")/../.."
V=$(sed 's/-.*//' VERSION); Z=build/dist/steMPC-$V-mpc-aarch64.zip
ssh "$1" 'mkdir -p /data/stempc-install'
scp -q "$Z" "$1:/data/stempc-install/release.zip"
ssh "$1" "V=$V sh -s" <<'END'
set -e
cd /data/stempc-install && unzip -qo release.zip && cd "steMPC-$V"
trap 'systemctl start acvs' EXIT
s=$(date +%s); systemctl stop acvs; echo "MPC stopped in $(($(date +%s) - s)) s"
systemctl stop stempc 2>/dev/null || true
sh install.sh -n -y | tail -n 2
systemd-run -q --collect --unit=stempc "/nvme/VST2 Plugins/jhirn - VST - steMPC/stemmerd"
sleep 2
END
