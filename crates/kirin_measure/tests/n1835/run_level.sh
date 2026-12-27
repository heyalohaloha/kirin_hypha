#!/usr/bin/env bash
# Supervisor only. Usage: run_level.sh oracle.tsv outputdir
set -uo pipefail
oracle="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
mkdir -p "$2"; out="$(cd "$2" && pwd)"
tests=crates/kirin_measure/tests/n1835; status=0
for rate in 44100 48000 88200 96000 176400 192000; do
 [[ -z "${KIRIN_N1835_RATE_FILTER:-}" || "$KIRIN_N1835_RATE_FILTER" == "$rate" ]] || continue
 for recipe in sine100 sine1000 sine10000 pink burst silence_return left_only anti dc very_quiet clip music_like; do
  [[ -z "${KIRIN_N1835_RECIPE_FILTER:-}" || "$KIRIN_N1835_RECIPE_FILTER" == "$recipe" ]] || continue
  pcm="$out/pcm-$rate-$recipe"
  python3 "$tests/level_fixtures.py" "$pcm" "$rate" "$recipe" >"$out/$rate-$recipe-pcm.log" || { status=1; continue; }
  for block in 32 512 2048; do
   [[ -z "${KIRIN_N1835_BLOCK_FILTER:-}" || "$KIRIN_N1835_BLOCK_FILTER" == "$block" ]] || continue
   slug="$rate-$recipe-$block"
   for run in 1 2; do
    export KIRIN_N1835_RATE="$rate" KIRIN_N1835_RECIPE="$recipe" KIRIN_N1835_BLOCK="$block" KIRIN_N1835_PCM="$pcm" KIRIN_N1835_LEVEL_TSV="$oracle" KIRIN_N1835_OUTPUT="$out/$slug-$run.tsv"
    cargo test -p kirin_measure --test n1835_native_harness level_native -- --ignored --nocapture >"$out/$slug-$run.log" 2>&1 || status=1
   done
   cmp "$out/$slug-1.tsv" "$out/$slug-2.tsv" >"$out/$slug-bit.log" 2>&1 || status=1
  done
 done
done
exit "$status"
