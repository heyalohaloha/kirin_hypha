#!/usr/bin/env bash
set -uo pipefail
oracle="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")";mkdir -p "$2";out="$(cd "$2" && pwd)";bad=0
for rate in 44100 48000 88200 96000 176400 192000;do
 [[ -z "${KIRIN_N1835_RATE_FILTER:-}" || "$KIRIN_N1835_RATE_FILTER" == "$rate" ]]||continue
 for run in 1 2;do
  KIRIN_N1835_RATE="$rate" KIRIN_N1835_LOW_CONTROL_TSV="$oracle" KIRIN_N1835_OUTPUT="$out/$rate-$run.tsv" cargo test -p kirin_measure --test n1835_native_harness low_control_native -- --ignored --nocapture >"$out/$rate-$run.log" 2>&1 || bad=1
 done
 cmp "$out/$rate-1.tsv" "$out/$rate-2.tsv" >"$out/$rate-bit.log" 2>&1||bad=1
done
exit "$bad"
