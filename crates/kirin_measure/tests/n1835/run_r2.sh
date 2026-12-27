#!/usr/bin/env bash
# Explicit supervisor-only native runner. Arguments:
# output N1829 N1830 N1831 N1832-R2 holdout sweep96 hidden96 phase96 quiet-r2 fold-1s level-independent k-coeff detuned-states.
set -uo pipefail
out="$1";mkdir -p "$out";out="$(cd "$out" && pwd)";here=crates/kirin_measure/tests/n1835;bad=0
bash "$here/run_all.sh" "$out" "$2" "$3" "$4" "$5" "$6" "$7" "$7" "$7" "$8" "$9" "${10}" || bad=1
bash "$here/run_fold.sh" "${11}" "$out/fold" || bad=1
bash "$here/run_level_independent.sh" "${12}" "${13}" "$out/level-independent" || bad=1
# Accepted R4 module must already be integrated in supervisor branch.
mkdir -p "$out/noise"
python3 "$here/common_noise.py" "$out/noise" >"$out/noise-source.tsv" || bad=1
KIRIN_N1835_NOISE_DIR="$out/noise" cargo test -p kirin_measure --test n1835_native_harness n1835_cross_language_noise -- --ignored --nocapture >"$out/noise-independent.log" 2>&1 || bad=1
# R4 per-row receipt is a separate integration test, only after accepted R3/R4 product module integration.
mkdir -p "$out/detuned"
for run in 1 2;do
 KIRIN_N1835_OUTPUT="$out/detuned/r4-$run.tsv" cargo test -p kirin_measure --test n1835_detuned -- --ignored --nocapture >"$out/detuned/r4-$run.log" 2>&1 || bad=1
done
python3 "$here/audit_supplement.py" fold "${11}" "$out/fold" >"$out/fold-coverage.tsv" || bad=1
python3 "$here/audit_supplement.py" level-independent "${12}" "$out/level-independent" >"$out/level-independent-coverage.tsv" || bad=1
python3 "$here/audit_supplement.py" detuned "${14}" "$out/detuned" >"$out/detuned-coverage.tsv" || bad=1
python3 "$here/rank_results.py" "$out" >"$out/r2-all-failed.tsv" || bad=1
exit "$bad"
