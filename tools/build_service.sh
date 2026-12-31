#!/bin/sh
# Cross-compiles the service (static) into build/gen2 or build/gen1.  Usage: tools/build_service.sh gen2|gen1
set -eu
cd "$(dirname "$0")/.."
case ${1:-} in gen2) export GOARCH=arm64 ;; gen1) export GOARCH=arm GOARM=7 ;; *) echo "gen2 or gen1"; exit 1 ;; esac
V="$(cat VERSION)+$(git describe --always --dirty 2>/dev/null || echo dev)"
CGO_ENABLED=0 GOOS=linux go build -C service -trimpath -ldflags "-s -w -X main.version=$V" -o "$PWD/build/$1/stemmerd" .
echo "built build/$1/stemmerd ($V)"
