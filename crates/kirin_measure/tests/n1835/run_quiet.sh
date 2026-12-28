#!/usr/bin/env bash
set -uo pipefail
oracle="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
mkdir -p "$2";out="$(cd "$2" && pwd)";here=crates/kirin_measure/tests/n1835;status=0
for rate in 44100 48000 88200 96000 176400 192000;do
 [[ -z "${KIRIN_N1835_RATE_FILTER:-}" || "$KIRIN_N1835_RATE_FILTER" == "$rate" ]]||continue
 for case in white_-120 white_-100 white_-85 white_-60 hum60_5 hum50_5 left_only gate_stops signal_only dc_-60 digital_zero decay_10dB_s;do
  [[ -z "${KIRIN_N1835_RECIPE_FILTER:-}" || "$KIRIN_N1835_RECIPE_FILTER" == "$case" ]]||continue
  for take in 1 2 3;do
   slug="$rate-$case-$take";pcm="$out/pcm-$slug"
   python3 "$here/quiet_fixture.py" "$pcm" "$rate" "$case" "$take" "$oracle" >"$out/$slug-pcm.log" || { status=1;continue; }
   for run in 1 2;do
    export KIRIN_N1835_RATE="$rate" KIRIN_N1835_RECIPE="$case" KIRIN_N1835_TAKE="$take" KIRIN_N1835_PCM="$pcm" KIRIN_N1835_QUIET_TSV="$oracle" KIRIN_N1835_OUTPUT="$out/$slug-$run.tsv"
    cargo test -p kirin_hypha_ffi --lib n1835_quiet_native -- --ignored --nocapture >"$out/$slug-$run.log" 2>&1 || status=1
   done
   cmp "$out/$slug-1.tsv" "$out/$slug-2.tsv" >"$out/$slug-bit.log" 2>&1 || status=1
  done
 done
done
exit "$status"
