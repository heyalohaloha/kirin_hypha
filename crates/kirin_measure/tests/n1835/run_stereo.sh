#!/usr/bin/env bash
set -uo pipefail
oracle="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
mkdir -p "$2";out="$(cd "$2" && pwd)"
testdir=crates/kirin_measure/tests/n1835; status=0
for rate in 44100 48000 88200 96000 176400 192000; do
 [[ -z "${KIRIN_N1835_RATE_FILTER:-}" || "$KIRIN_N1835_RATE_FILTER" == "$rate" ]] || continue
 for recipe in gain_r0 gain_r0.1 gain_r1 gain_r6 delay0 delay1 delay_half delay1ms right_invert right_lowcut width0 width50 width150 right_silent left_silent both_silent delay_3s; do
  [[ -z "${KIRIN_N1835_RECIPE_FILTER:-}" || "$KIRIN_N1835_RECIPE_FILTER" == "$recipe" ]] || continue
  for hz in 20 25 31.5 40 50 63 80 100 125 160 200 250 315 400 500 630 800 1000 1250 1600 2000 2500 3150 4000 5000 6300 8000 10000 12500 16000 20000; do
   [[ -z "${KIRIN_N1835_HZ_FILTER:-}" || "$KIRIN_N1835_HZ_FILTER" == "$hz" ]] || continue
   slug="$rate-$recipe-$hz";pcm="$out/pcm-$slug"
   python3 "$testdir/stereo_fixture.py" "$pcm" "$rate" "$recipe" "$hz" || { status=1;continue; }
   for run in 1 2; do
    export KIRIN_N1835_RATE="$rate" KIRIN_N1835_RECIPE="$recipe" KIRIN_N1835_HZ="$hz" KIRIN_N1835_PCM="$pcm" KIRIN_N1835_STEREO_TSV="$oracle" KIRIN_N1835_OUTPUT="$out/$slug-$run.tsv"
    cargo test -p kirin_measure --test n1835_native_harness stereo_native -- --ignored --nocapture >"$out/$slug-$run.log" 2>&1 || status=1
   done
   cmp "$out/$slug-1.tsv" "$out/$slug-2.tsv" >"$out/$slug-bit.log" 2>&1 || status=1
  done
 done
done
exit "$status"
