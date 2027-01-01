#!/bin/sh
# Fetch Open MPC's plugin tools (open-mpc/mpc-vst-plugins) at one pinned commit into tmp/openmpc, once per commit: only
# the folders the build uses, because the whole repository is very large. Prints the folder. Safe to run again after an
# interrupted fetch.
set -eu
REF=${OPENMPC_REF:-85c262eb846c9565a2b38560e8eaf62d409c4084}
OUT=$PWD/tmp/openmpc/$REF
if [ ! -f "$OUT/.complete" ]; then
	mkdir -p "$OUT"
	(
		cd "$OUT"
		git init -q
		git config remote.origin.url https://github.com/open-mpc/mpc-vst-plugins.git
		git config remote.origin.promisor true
		git config remote.origin.partialclonefilter blob:none
		git sparse-checkout set --cone tools wrapper
		git fetch -q --depth 1 --filter=blob:none origin "$REF"
		git -c advice.detachedHead=false checkout -q FETCH_HEAD
	) >&2
	touch "$OUT/.complete"
fi
echo "$OUT"
