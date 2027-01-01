#!/bin/sh
# Rebuild the two Blood benchmark apps from the committed snapshot.
# Usage: benchmarks/competitors/blood/build.sh [blood-checkout]
# Env:
#   BLOOD       compiler command (default: blood)
#   BLOOD_CC    Clang wrapper with wgpu-native v29 includes/libs (pkg/ui/README.md)
#   BLOOD_CPU   target CPU level (default: generic so Ivy Bridge can run it)
set -eu
ROOT=$(CDPATH='' cd -- "$(dirname -- "$0")/../../.." && pwd)
BLOOD_REPO=${1:-$ROOT/../blood}
BLOOD_REPO=$(CDPATH='' cd -- "$BLOOD_REPO" && pwd)
BLOOD_BIN=${BLOOD:-blood}
BLOOD_CPU=${BLOOD_CPU:-generic}
export BLOOD_CPU
python3 "$ROOT/benchmarks/competitors/install.py" --framework blood --root "$(dirname -- "$BLOOD_REPO")"
mkdir -p "$BLOOD_REPO/build/bench"
(
  cd "$BLOOD_REPO"
  "$BLOOD_BIN" build blood_random_bench.main -o build/bench/blood_random_bench
  "$BLOOD_BIN" build blood_deep_tree_bench.main -o build/bench/blood_deep_tree_bench
)
