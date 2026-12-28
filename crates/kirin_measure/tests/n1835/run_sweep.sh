#!/usr/bin/env bash
set -uo pipefail
# One independent source table per kind; no pretense that unaligned data is a receipt.
kind="$1";oracle="$(cd "$(dirname "$2")" && pwd)/$(basename "$2")"
mkdir -p "$3";out="$(cd "$3" && pwd)";here=crates/kirin_measure/tests/n1835;status=0
case "$kind" in
 base|-100|-80) recipes=(tanh1 tanh3 tanh12 asym1 asym3 asym12 clip oneclip half q16 q12 preEQ_clip postEQ_clip preHP_clip postHP_clip q3 h2_70 h3_80 delay512 polarity gain6 identity cubic softclip);delays=(0);;
 hidden) recipes=(release50 release1000 os4_clip preEQ_clip_hidden preHP30_tanh left_distort right_distort delay_half dc40_tanh gain_step1dB);delays=(0);;
 phase) recipes=(tanh3 asym3);delays=(-0.5 0.5 2 4.5);;
 *) exit 2;;
esac
for rate in 44100 48000 88200 96000 176400 192000;do
 [[ -z "${KIRIN_N1835_RATE_FILTER:-}" || "$KIRIN_N1835_RATE_FILTER" == "$rate" ]]||continue
 for recipe in "${recipes[@]}";do
  [[ -z "${KIRIN_N1835_RECIPE_FILTER:-}" || "$KIRIN_N1835_RECIPE_FILTER" == "$recipe" ]]||continue
  for level in -6 -18 -30;do
   [[ -z "${KIRIN_N1835_LEVEL_FILTER:-}" || "$KIRIN_N1835_LEVEL_FILTER" == "$level" ]]||continue
   for delay in "${delays[@]}";do
    slug="$rate-$recipe-$level-$delay";pcm="$out/pcm-$slug"
    python3 "$here/sweep_fixture.py" "$pcm" "$rate" "$level" "$recipe" "$kind" "$delay" || { status=1;continue; }
    for run in 1 2;do
     export KIRIN_N1835_RATE="$rate" KIRIN_N1835_RECIPE="$recipe" KIRIN_N1835_LEVEL="$level" KIRIN_N1835_SWEEP_KIND="$kind" KIRIN_N1835_DELAY="$delay" KIRIN_N1835_PCM="$pcm" KIRIN_N1835_SWEEP_TSV="$oracle" KIRIN_N1835_OUTPUT="$out/$slug-$run.tsv"
     cargo test -p kirin_measure --test n1835_native_harness sweep_native -- --ignored --nocapture >"$out/$slug-$run.log" 2>&1 || status=1
    done
    cmp "$out/$slug-1.tsv" "$out/$slug-2.tsv" >"$out/$slug-bit.log" 2>&1 || status=1
   done
  done
 done
done
exit "$status"
