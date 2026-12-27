#!/usr/bin/env bash
# Supervisor only: invoke from clean archived workspace root, not main Mac.
set -uo pipefail
out="$1"; mkdir -p "$out"; out="$(cd "$out" && pwd)"
tests=crates/kirin_measure/tests/n1835
rate_filter="${KIRIN_N1835_RATE_FILTER:-}"; recipe_filter="${KIRIN_N1835_RECIPE_FILTER:-}"
phase_filter="${KIRIN_N1835_PHASE_FILTER:-}"
status=0
for rate in 44100 48000 88200 96000 176400 192000; do
  [[ -z "$rate_filter" || "$rate_filter" == "$rate" ]] || continue
  for recipe in clip_then_lowcut hum50_-70 hum60_-70 release100ms tape_PM0.5 tape_PM6 between_take_drift; do
    [[ -z "$recipe_filter" || "$recipe_filter" == "$recipe" ]] || continue
    for phase in {0..7}; do
      [[ -z "$phase_filter" || "$phase_filter" == "$phase" ]] || continue
      slug="$rate-$recipe-$phase"; pcm="$out/pcm-$slug"
      python3 "$tests/fixtures.py" "$pcm" "$rate" "$recipe" "$phase" || { status=1; continue; }
      for run in 1 2; do
        export KIRIN_N1835_RATE="$rate" KIRIN_N1835_RECIPE="$recipe" KIRIN_N1835_PHASE="$phase" KIRIN_N1835_PCM="$pcm" KIRIN_N1835_OUTPUT="$out/$slug-$run.tsv"
        cargo test -p kirin_measure --test n1835_native_harness -- --ignored --nocapture >"$out/$slug-$run.log" 2>&1 || status=1
      done
      cmp "$out/$slug-1.tsv" "$out/$slug-2.tsv" >"$out/$slug-bit.log" 2>&1 || status=1
    done
  done
done
exit "$status"
