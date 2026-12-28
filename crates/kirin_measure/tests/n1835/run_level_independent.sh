#!/usr/bin/env bash
# Test-only independent Rust calculation, not product acceptance.
set -uo pipefail
oracle="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
coeff="$(cd "$(dirname "$2")" && pwd)/$(basename "$2")"
mkdir -p "$3";out="$(cd "$3" && pwd)";here=crates/kirin_measure/tests/n1835;bad=0
for rate in 44100 48000 88200 96000 176400 192000;do
 [[ -z "${KIRIN_N1835_RATE_FILTER:-}" || "$KIRIN_N1835_RATE_FILTER" == "$rate" ]]||continue
 for recipe in sine100 sine1000 sine10000 pink burst silence_return left_only anti dc very_quiet clip music_like;do
  [[ -z "${KIRIN_N1835_RECIPE_FILTER:-}" || "$KIRIN_N1835_RECIPE_FILTER" == "$recipe" ]]||continue
  slug="$rate-$recipe";pcm="$out/pcm-$slug"
  python3 "$here/level_fixtures.py" "$pcm" "$rate" "$recipe" >"$out/$slug-pcm.log" || { bad=1;continue; }
  for run in 1 2;do
   export KIRIN_N1835_RATE="$rate" KIRIN_N1835_RECIPE="$recipe" KIRIN_N1835_PCM="$pcm" KIRIN_N1835_LEVEL_INDEPENDENT_TSV="$oracle" KIRIN_N1835_K_COEFF="$coeff" KIRIN_N1835_OUTPUT="$out/$slug-$run.tsv"
   cargo test -p kirin_measure --test n1835_native_harness n1835_level_independent -- --ignored --nocapture >"$out/$slug-$run.log" 2>&1 || bad=1
  done
  cmp "$out/$slug-1.tsv" "$out/$slug-2.tsv" >"$out/$slug-bit.log" 2>&1 || bad=1
 done
done
exit "$bad"
