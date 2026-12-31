#!/bin/bash
# Builds the stem engine from pinned sources and our patches.
#   build.sh            for the Gen2 MPCs (Cortex-A76), into build/gen2/bs_roformer-cli
#   build.sh desktop    for this computer, macOS or Linux, into build/desktop/bs_roformer-cli
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd); ROOT=$(cd "$HERE/../.." && pwd); mkdir -p "$ROOT/build"; cd "$ROOT/build"
[ -d venv ] || { python3 -m venv venv; venv/bin/pip install -q ziglang==0.17.1 cmake==4.5.2; }
export MPC_PY=$ROOT/build/venv/bin/python PATH=$ROOT/build/venv/bin:$PATH
get() { # url commit dir patch
  [ -d "$3" ] && return; git init -q "$3"; git -C "$3" fetch -q --depth 1 "$1" "$2"; git -C "$3" checkout -q FETCH_HEAD; git -C "$3" apply --whitespace=nowarn "$HERE/patches/$4"; }
get https://github.com/chenmozhijin/BSRoformer.cpp a7b9625f0f4146cacf3c46080d1139833cd4d4c2 engine bsroformer.patch
get https://github.com/ggml-org/ggml f158c1924db896324d47aa7ef6314a86540584b5 ggml ggml.patch
COMMON=(-DCMAKE_BUILD_TYPE=Release -DGGML_DIR="$ROOT/build/ggml" -DGGML_OPENMP=OFF -DGGML_CUDA=OFF -DGGML_VULKAN=OFF -DGGML_LLAMAFILE=ON
  -DBUILD_SHARED_LIBS=OFF -DBSR_BUILD_CLI=ON -DBSR_BUILD_TESTS=OFF)
if [ "${1:-}" = desktop ]; then # with the computer's own compiler, and on the processor as on the MPC: no Metal, no Accelerate
  to=desktop; out=out-desktop
  FLAGS=(-DGGML_NATIVE=ON -DGGML_METAL=OFF -DGGML_BLAS=OFF -DGGML_ACCELERATE=OFF)
else
  to=gen2; out=out
  FLAGS=(-DGGML_NATIVE=OFF -DCMAKE_TOOLCHAIN_FILE="$HERE/toolchain/mpc.cmake" -DCMAKE_C_FLAGS="-mcpu=cortex_a76 -O3" -DCMAKE_CXX_FLAGS="-mcpu=cortex_a76 -O3")
fi
mkdir -p $to
cmake -S engine -B $out "${COMMON[@]}" "${FLAGS[@]}" > $to/build.log 2>&1 || { tail -30 $to/build.log; exit 1; }
cmake --build $out -j 6 >> $to/build.log 2>&1 || { tail -30 $to/build.log; exit 1; }
cp $out/bs_roformer-cli $to/; ls -la $to/bs_roformer-cli
