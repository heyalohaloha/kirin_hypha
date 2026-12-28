#!/usr/bin/env bash
# Supervisor native run only; generate one case at a time.
set -uo pipefail
oracle="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
mkdir -p "$2";out="$(cd "$2" && pwd)";here=crates/kirin_measure/tests/n1835;bad=0
for rate in 44100 48000 88200 96000 176400 192000;do
 [[ -z "${KIRIN_N1835_RATE_FILTER:-}" || "$KIRIN_N1835_RATE_FILTER" == "$rate" ]]||continue
 for recipe in identity gain6 polarity tanh asym clip half quant16 quant12 quant3 H2 H3;do
  [[ -z "${KIRIN_N1835_RECIPE_FILTER:-}" || "$KIRIN_N1835_RECIPE_FILTER" == "$recipe" ]]||continue
  for level in -6 -18 -30;do
   for frequency in "$((rate/5))" "$((rate/5+1))";do
    slug="$rate-$recipe-$level-$frequency";pcm="$out/pcm-$slug"
    python3 "$here/fold_fixture.py" "$pcm" "$rate" "$level" "$recipe" "$frequency" || { bad=1;continue; }
    for run in 1 2;do
     export KIRIN_N1835_RATE="$rate" KIRIN_N1835_RECIPE="$recipe" KIRIN_N1835_LEVEL="$level" KIRIN_N1835_FREQUENCY="$frequency" KIRIN_N1835_PCM="$pcm" KIRIN_N1835_FOLD_TSV="$oracle" KIRIN_N1835_OUTPUT="$out/$slug-$run.tsv"
     cargo test -p kirin_measure --test n1835_native_harness n1835_fold_native -- --ignored --nocapture >"$out/$slug-$run.log" 2>&1 || bad=1
    done
    cmp "$out/$slug-1.tsv" "$out/$slug-2.tsv" >"$out/$slug-bit.log" 2>&1 || bad=1
   done
  done
 done
done
exit "$bad"
