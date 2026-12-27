#!/usr/bin/env bash
# Supervisor only, from fixed archived workspace root.
# args outputdir N1829.tsv N1830.tsv N1831.tsv N1832.tsv.
set -uo pipefail
out="$1";mkdir -p "$out";out="$(cd "$out" && pwd)"
here=crates/kirin_measure/tests/n1835;status=0
bash "$here/run.sh" "$out/correlated" || status=1
bash "$here/run_time.sh" "$2" "$out/time" || status=1
bash "$here/run_distortion.sh" "$3" "$out/distortion" || status=1
bash "$here/run_stereo.sh" "$4" "$out/stereo" || status=1
bash "$here/run_level.sh" "$5" "$out/level" || status=1
for spec in "correlated:$here/correlated.tsv" "time:$2" "distortion:$3" "stereo:$4" "level:$5";do
 scope="${spec%%:*}";src="${spec#*:}"
 python3 "$here/audit_coverage.py" "$scope" "$src" "$out/$scope" >"$out/$scope-coverage.tsv" || status=1
done
if (( $# >= 12 )); then
 bash "$here/run_holdout.sh" "$out/holdout" || status=1
 python3 "$here/audit_sweep_holdout.py" holdout "$6" "$out/holdout" >"$out/holdout-coverage.tsv" || status=1
 kinds=(base -100 -80 hidden phase);sources=("$7" "$8" "$9" "${10}" "${11}")
 for i in "${!kinds[@]}";do
  kind="${kinds[$i]}";src="${sources[$i]}"
  bash "$here/run_sweep.sh" "$kind" "$src" "$out/sweep-$kind" || status=1
  python3 "$here/audit_sweep_holdout.py" "$kind" "$src" "$out/sweep-$kind" >"$out/sweep-$kind-coverage.tsv" || status=1
 done
 bash "$here/run_quiet.sh" "$12" "$out/quiet" || status=1
 python3 "$here/audit_sweep_holdout.py" quiet "$12" "$out/quiet" >"$out/quiet-coverage.tsv" || status=1
else
 echo "Only five adapters selected; holdout/sweep/quiet are not covered" >&2
 status=1
fi
python3 "$here/rank_results.py" "$out" >"$out/all-failed.tsv" || status=1
exit "$status"
