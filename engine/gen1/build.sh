#!/bin/bash
# Builds the stem engine for the 32-bit MPCs (Cortex-A17) into build/gen1/bs_roformer-cli. With "test": its self-check, for qemu-arm or an MPC.
#   build.sh desktop    the same arithmetic for this computer, into build/desktop/gen1: Intel code, which an Apple Silicon Mac runs too
set -euo pipefail
if [ "${1:-}" = desktop ]; then
  cd "$(dirname "$0")/../.."; mkdir -p build/desktop
  [ "$(uname)" != Darwin ] || ARCH="-arch x86_64"
  exec c++ ${ARCH:-} -O3 -std=c++17 -mavx2 -mfma -pthread engine/gen1/stems.cpp -o build/desktop/gen1
fi
cd "$(dirname "$0")/../.."; mkdir -p build/gen1; V=build/venv
[ -d $V ] || { python3 -m venv $V; $V/bin/pip install -q ziglang==0.17.1 cmake==4.5.2; } # the same as engine/gen2/build.sh
from=stems; to=bs_roformer-cli; [ "${1:-}" != test ] || { from=bench; to=bench; }
$V/bin/python -m ziglang c++ -target arm-linux-musleabihf -mcpu=cortex_a17 -D_FILE_OFFSET_BITS=64 -O3 -std=c++17 -Wall -Wno-unused-function \
  -static -s engine/gen1/$from.cpp -o build/gen1/$to
ls -l build/gen1/$to
