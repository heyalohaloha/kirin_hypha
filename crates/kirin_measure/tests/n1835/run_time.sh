#!/usr/bin/env bash
# Supervisor only: N1829 exact independent envelope adapter.
set -uo pipefail
oracle="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
mkdir -p "$2"; out="$(cd "$2" && pwd)"
tests=crates/kirin_measure/tests/n1835; status=0
for rate in 44100 48000 88200 96000 176400 192000; do
 [[ -z "${KIRIN_N1835_RATE_FILTER:-}" || "$KIRIN_N1835_RATE_FILTER" == "$rate" ]] || continue
 for recipe in tau0.1 tau1 tau10 tau100 tau1000 hold50 lookahead5 two_stage delay480 unity; do
  [[ -z "${KIRIN_N1835_RECIPE_FILTER:-}" || "$KIRIN_N1835_RECIPE_FILTER" == "$recipe" ]] || continue
  slug="$rate-$recipe"; pcm="$out/pcm-$slug"
  python3 "$tests/time_fixture.py" "$pcm" "$rate" "$recipe" || { status=1; continue; }
  for run in 1 2; do
   export KIRIN_N1835_RATE="$rate" KIRIN_N1835_RECIPE="$recipe" KIRIN_N1835_PCM="$pcm" KIRIN_N1835_TIME_TSV="$oracle" KIRIN_N1835_OUTPUT="$out/$slug-$run.tsv"
   cargo test -p kirin_measure --test n1835_native_harness time_native -- --ignored --nocapture >"$out/$slug-$run.log" 2>&1 || status=1
  done
  cmp "$out/$slug-1.tsv" "$out/$slug-2.tsv" >"$out/$slug-bit.log" 2>&1 || status=1
 done
done
exit "$status"
