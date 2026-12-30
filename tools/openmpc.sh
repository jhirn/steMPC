#!/bin/sh
# Fetch Open MPC's plugin tools (open-mpc/mpc-vst-plugins) at one pinned commit into tmp/openmpc, once per commit: only
# the folders the build uses, because the whole repository is very large. Prints the folder. Safe to run again after an
# interrupted fetch.
set -eu
REF=${OPENMPC_REF:-667e2496b14bc8b369f365d94f4b4f539bf8257b}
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
