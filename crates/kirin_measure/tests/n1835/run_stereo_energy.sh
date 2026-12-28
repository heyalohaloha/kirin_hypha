#!/usr/bin/env bash
# Native supervisor only, partition as needed. Each receipt includes exact context.
set -uo pipefail
oracle="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
mkdir -p "$2";out="$(cd "$2" && pwd)";bad=0
python3 - "$oracle" <<'PY' >"$out/jobs.tsv"
import csv,sys
seen=set()
for r in csv.DictReader(open(sys.argv[1]),delimiter='\t'):
 if r['context']not in ('same_source','uncorrelated','opposite_source','L_input_only','R_input_only'):continue
 k=(r['rate'],r['case'],r['hz'],r['context'])
 if k not in seen:print(*k,sep='\t');seen.add(k)
PY
while IFS=$'\t' read -r rate recipe hz context;do
 [[ -z "${KIRIN_N1835_RATE_FILTER:-}" || "$KIRIN_N1835_RATE_FILTER" == "$rate" ]]||continue
 [[ -z "${KIRIN_N1835_RECIPE_FILTER:-}" || "$KIRIN_N1835_RECIPE_FILTER" == "$recipe" ]]||continue
 [[ -z "${KIRIN_N1835_CONTEXT_FILTER:-}" || "$KIRIN_N1835_CONTEXT_FILTER" == "$context" ]]||continue
 slug="$rate-$recipe-$hz-$context"
 for run in 1 2;do
  export KIRIN_N1835_RATE="$rate" KIRIN_N1835_RECIPE="$recipe" KIRIN_N1835_HZ="$hz" KIRIN_N1835_CONTEXT="$context" KIRIN_N1835_STEREO_ENERGY_TSV="$oracle" KIRIN_N1835_OUTPUT="$out/$slug-$run.tsv"
  cargo test -p kirin_measure --test n1835_native_harness n1835_stereo_energy_native -- --ignored --nocapture >"$out/$slug-$run.log" 2>&1 || bad=1
 done
 cmp "$out/$slug-1.tsv" "$out/$slug-2.tsv" >"$out/$slug-bit.log" 2>&1 || bad=1
done <"$out/jobs.tsv"
exit "$bad"
