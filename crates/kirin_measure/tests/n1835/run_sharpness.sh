#!/usr/bin/env bash
# Independent MoSQITo expected input; native supervisor comparison only.
set -uo pipefail
oracle="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
mkdir -p "$2";out="$(cd "$2" && pwd)";here=crates/kirin_measure/tests/n1835;bad=0
python3 - "$oracle" <<'PY' >"$out/jobs.tsv"
import csv,sys
seen=set()
for r in csv.DictReader(open(sys.argv[1]),delimiter='\t'):
 k=(r['rate'],r['recipe'])
 if k not in seen:print(*k,sep='\t');seen.add(k)
PY
while IFS=$'\t' read -r rate recipe;do
 slug="$rate-$recipe";pcm="$out/pcm-$slug"
 python3 "$here/level_fixtures.py" "$pcm" "$rate" "$recipe" >"$out/$slug-pcm.log" || { bad=1;continue; }
 for run in 1 2;do
  export KIRIN_N1835_RATE="$rate" KIRIN_N1835_RECIPE="$recipe" KIRIN_N1835_PCM="$pcm" KIRIN_N1835_SHARP_TSV="$oracle" KIRIN_N1835_OUTPUT="$out/$slug-$run.tsv"
  cargo test -p kirin_measure --test n1835_native_harness n1835_sharp_native -- --ignored --nocapture >"$out/$slug-$run.log" 2>&1 || bad=1
 done
 cmp "$out/$slug-1.tsv" "$out/$slug-2.tsv" >"$out/$slug-bit.log" 2>&1 || bad=1
done <"$out/jobs.tsv"
exit "$bad"
