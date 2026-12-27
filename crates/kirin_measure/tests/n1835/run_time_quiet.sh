#!/usr/bin/env bash
# Explicit supervisor native run; no actual DAW or receipt authentication.
set -uo pipefail
at="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")";aq="$(cd "$(dirname "$2")" && pwd)/$(basename "$2")";mkdir -p "$3";out="$(cd "$3" && pwd)";here=crates/kirin_measure/tests/n1835;bad=0
for rate in 44100 48000 88200 96000 176400 192000;do
 [[ -z "${KIRIN_N1835_RATE_FILTER:-}" || "$KIRIN_N1835_RATE_FILTER" == "$rate" ]]||continue
 for recipe in tau0.1 tau1 tau10 tau100 tau1000 hold50 lookahead5 two_stage delay480 unity;do
  for run in 1 2;do
   KIRIN_N1835_RATE="$rate" KIRIN_N1835_RECIPE="$recipe" KIRIN_N1835_TIME_SUPPLEMENT="$at" KIRIN_N1835_OUTPUT="$out/time-$rate-$recipe-$run.tsv" cargo test -p kirin_measure --test n1835_native_harness time_supplement_native -- --ignored --nocapture >"$out/time-$rate-$recipe-$run.log" 2>&1||bad=1
  done
  cmp "$out/time-$rate-$recipe-1.tsv" "$out/time-$rate-$recipe-2.tsv" >"$out/time-$rate-$recipe-bit.log" 2>&1||bad=1
 done
 for recipe in white_-120 white_-100 white_-85 white_-60 hum60_5 hum50_5 left_only gate_stops signal_only dc_-60 digital_zero decay_10dB_s;do
  pcm="$out/pcm-$rate-$recipe";python3 "$here/quiet_full_oracle.py" "$pcm" "$rate" "$recipe"||{ bad=1;continue; }
  for run in 1 2;do
   KIRIN_N1835_RATE="$rate" KIRIN_N1835_RECIPE="$recipe" KIRIN_N1835_PCM="$pcm" KIRIN_N1835_QUIET_FULL="$aq" KIRIN_N1835_OUTPUT="$out/quiet-$rate-$recipe-$run.tsv" cargo test -p kirin_measure --test n1835_native_harness quiet_full_native -- --ignored --nocapture >"$out/quiet-$rate-$recipe-$run.log" 2>&1||bad=1
  done
  cmp "$out/quiet-$rate-$recipe-1.tsv" "$out/quiet-$rate-$recipe-2.tsv" >"$out/quiet-$rate-$recipe-bit.log" 2>&1||bad=1
 done
done
exit "$bad"
