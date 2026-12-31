#!/bin/bash
# Packages the built plugin as an Open MPC zip in build/dist and checks it. No model is in it.
# Usage: tools/release/package.sh gen2|gen1      after mise run build or mise run build:gen1
set -euo pipefail
cd "$(dirname "$0")/../.."
case ${1:-} in
gen2) ARCH=aarch64 SO=plugin/build/aarch64/stempc.so
  NEEDS="MPC Live III" SIZE="350 MB for 6 stems" ;;
gen1) ARCH=armv7 SO=plugin/build/stempc.so
  NEEDS="a 32-bit MPC" SIZE="100 to 460 MB, kept as 50 to 230 MB" ;;
*) echo "gen2 or gen1"; exit 1 ;;
esac
O=$(tools/openmpc.sh)
VERSION=$(sed 's/-.*//' VERSION)
ZIP=steMPC-$VERSION-mpc-$ARCH.zip
mkdir -p build/dist
S=$(mktemp -d build/stage.XXXXXX); trap 'rm -rf "$S"' EXIT # a fresh folder, so nothing from an earlier build gets in
mkdir "$S/script" "$S/licenses"
cp plugin/script/stempc.lua plugin/script/stempc.ini "$S/script/"
cp plugin/art/icons.LICENSE "$S/licenses/lucide-icons.txt"
if [ "$1" = gen2 ]; then # Gen1's engine is our own
  cp build/engine/LICENSE "$S/licenses/BSRoformer.cpp.txt"
  cp build/ggml/LICENSE "$S/licenses/ggml.txt"
fi
cp "build/$1/stemmerd" "build/$1/bs_roformer-cli" "$SO" "$S/"
python "$O/tools/release.py" --so "$S/stempc.so" --skin "plugin/build/skin/jhirn - VST - steMPC" \
  --entry plugin/build/pluginlist-entry.xml --version "$VERSION" --id stempc --repo "$STEMMER_REPO" --license MIT \
  --extra "$S/stemmerd:stemmerd" --extra "$S/bs_roformer-cli:bs_roformer-cli" --extra "$S/script:script" --extra "$S/licenses:licenses" --extra LICENSE:LICENSE \
  --user-data models --min-os 3.11 --retire "Pragmatic Idealist - VST - steMPC" \
  --asset-name steMPC \
  --about "Splits a sample into stems on the MPC and adds them to the sample pool." \
  --requires "$NEEDS, MPC OS 3.11, with Preferences > Enhancements > Unverified Controller Scripts on. Downloads a model from Hugging Face on first use ($SIZE)." \
  -o build/dist
python tools/release/finish_zip.py "build/dist/$ZIP"
python "$O/tools/catalog_check.py" "build/dist/$ZIP" --catalog --expect-id stempc --expect-repo "$STEMMER_REPO"
# Install, upgrade and uninstall it in a scratch folder, on Linux as on the MPC. The version is given because Open MPC's installer stops without a
# word when --min-os is set and there is no MPC to ask.
docker run --rm -e MPC_TEST_OSV=3.11.0.12 -v "$O":/mv:ro -v "$PWD/build/dist":/z:ro python:3.11-slim \
  python3 /mv/tools/install_smoke.py "/z/$ZIP"
docker run --rm -e MPC_TEST_OSV=3.11.0.12 -v "$PWD/build/dist":/z:ro -v "$PWD/tools/release":/t:ro python:3.11-slim \
  sh /t/uninstall_test.sh "/z/$ZIP"
ls -l "build/dist/$ZIP"
