#!/usr/bin/env bash
set -euo pipefail
# Only execute on an authorized CI/test runner. All tests, dependencies and
# receipts are separated from the product's locked workspace and packages.
root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
mode="${1:-}"
case "$mode" in
  --candidate-lock) [ "$#" -eq 1 ];;
  --pinned-lock) [ "$#" -eq 3 ];;
  *) printf '%s\n' 'usage: bash scripts/test_vendor_ebur128_hypha.sh --pinned-lock ABS_LOCK SHA256 | --candidate-lock' >&2; exit 64;;
esac
sha_file() {
  if command -v shasum >/dev/null 2>&1; then shasum -a 256 "$1" | awk '{print $1}'
  else sha256sum "$1" | awk '{print $1}'; fi
}
scratch="$(mktemp -d "${RUNNER_TEMP:-${TMPDIR:-/tmp}}/hypha-ebur128-oracle.XXXXXXXX")"
printf 'output=%s\n' "$scratch"
asset=test_signals/S-1_1kHz_sine_m6dBFS_10s.wav
commit="$(git -C "$root" rev-parse HEAD)"
git -C "$root" archive "$commit" vendor/ebur128 "$asset" | tar -xf - -C "$scratch"
expected_audio=5e526afe85549fe7daeace8824696f6b1adf7238273cd30e7132f87c8ea77a1d
[ "$(sha_file "$scratch/$asset")" = "$expected_audio" ] || { echo 'fixture SHA mismatch' >&2; exit 1; }
manifest="$scratch/vendor/ebur128/Cargo.toml"
lock="$scratch/vendor/ebur128/Cargo.lock"
printf 'commit=%s\naudio_sha256=%s\nlock_mode=%s\n' "$commit" "$expected_audio" "$mode" | tee "$scratch/source.txt"
if [ "$mode" = --candidate-lock ]; then
  cargo generate-lockfile --manifest-path "$manifest" 2>&1 | tee "$scratch/resolver.txt"
else
  [ -f "$2" ] && [ "$(sha_file "$2")" = "$3" ] || { echo 'pinned lock unavailable or SHA mismatch' >&2; exit 1; }
  cp -- "$2" "$lock"
fi
locksha="$(sha_file "$lock")"
cp -- "$lock" "$scratch/oracle-lock.txt"
printf 'lock_sha256=%s\n' "$locksha" | tee -a "$scratch/source.txt"
export CARGO_TARGET_DIR="$scratch/target"
list="$scratch/tests.txt"
cargo test --locked --release --manifest-path "$manifest" --lib -- --list 2>&1 | tee "$list"
check() {
  local passed="$1" ignored="$2" prefix="$3" found logfile
  found="$(awk -v prefix="$prefix" 'index($0,prefix)==1 && /: test$/ {count++} END {print count+0}' "$list")"
  [ "$found" -eq "$((passed + ignored))" ] || { echo "$prefix: expected $((passed + ignored)), found $found" >&2; exit 1; }
  logfile="$scratch/${prefix//:/_}.txt"
  cargo test --locked --release --manifest-path "$manifest" --lib "$prefix" -- --nocapture 2>&1 | tee "$logfile"
  grep -q "^test result: ok\. $passed passed; 0 failed; $ignored ignored;" "$logfile"
}
check 5 0 ebur128::cached_window::tests::
check 9 1 ebur128::cached_summary::tests::
check 3 0 ebur128::gating_sums::tests::
check 2 0 ebur128::tests::lra_
# Every other vendor test, with the reference sine values of the 100 ms LRA grid.
cargo test --locked --release --manifest-path "$manifest" --lib 2>&1 | tee "$scratch/all-lib.txt"
grep -qE '^test result: ok\. [0-9]+ passed; 0 failed; 1 ignored;' "$scratch/all-lib.txt"
[ "$(sha_file "$lock")" = "$locksha" ]
