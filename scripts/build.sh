#!/bin/sh
# Build and validate side-show locally, then put the licences and cheat sheet in the zip.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
export PATH="$ROOT/scripts/shims:$PATH"
if [ -z "${HOME:-}" ]; then HOME="${USERPROFILE:-$ROOT}"; export HOME; fi

if [ -f scripts/fetch-sdk.sh ]; then
  sh scripts/fetch-sdk.sh
fi

sed -i 's/-O2/-Oz/' sdk/tools/build.sh  # this showpiece needs the smaller build
sh sdk/tools/build.sh ../firmware/side-show
python3 scripts/package.py
node sdk/tools/vibe-check.mjs sdk/build/side-show.wasm \
  --manifest firmware/side-show/firmware.json --seconds 5
