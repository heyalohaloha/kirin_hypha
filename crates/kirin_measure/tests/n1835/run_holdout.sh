#!/usr/bin/env bash
set -uo pipefail
mkdir -p "$1";out="$(cd "$1" && pwd)";here=crates/kirin_measure/tests/n1835;status=0
for rate in 44100 48000 88200 96000 176400 192000;do
 [[ -z "${KIRIN_N1835_RATE_FILTER:-}" || "$KIRIN_N1835_RATE_FILTER" == "$rate" ]]||continue
 for case in identity clip_fixed clip_hard quant16 white_-90 white_-70 delay512 eq_fixed move_10_6 move_2_1 move_0.5_3 move_20_0.5;do
  [[ -z "${KIRIN_N1835_RECIPE_FILTER:-}" || "$KIRIN_N1835_RECIPE_FILTER" == "$case" ]]||continue
  for phase in {0..7};do
   [[ -z "${KIRIN_N1835_PHASE_FILTER:-}" || "$KIRIN_N1835_PHASE_FILTER" == "$phase" ]]||continue
   for level in -6 0 6;do
    [[ -z "${KIRIN_N1835_LEVEL_FILTER:-}" || "$KIRIN_N1835_LEVEL_FILTER" == "$level" ]]||continue
    slug="$rate-$case-$phase-$level";pcm="$out/pcm-$slug"
    python3 "$here/holdout_fixture.py" "$pcm" "$rate" "$case" "$phase" "$level" || { status=1;continue; }
    for run in 1 2;do
     export KIRIN_N1835_RATE="$rate" KIRIN_N1835_RECIPE="$case" KIRIN_N1835_PHASE="$phase" KIRIN_N1835_LEVEL="$level" KIRIN_N1835_PCM="$pcm" KIRIN_N1835_OUTPUT="$out/$slug-$run.tsv"
     cargo test -p kirin_measure --test n1835_native_harness holdout_native -- --ignored --nocapture >"$out/$slug-$run.log" 2>&1 || status=1
    done
    cmp "$out/$slug-1.tsv" "$out/$slug-2.tsv" >"$out/$slug-bit.log" 2>&1 || status=1
   done
  done
 done
done
exit "$status"
