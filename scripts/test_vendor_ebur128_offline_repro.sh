#!/usr/bin/env bash
# Authorized isolated executor with outbound network disabled, never the product workspace.
# Requires an already reviewed Cargo-vendor dir and the SHA of its external inventory.
set -euo pipefail
if [[ "$#" -ne 5 ]]; then
    echo 'usage: bash scripts/test_vendor_ebur128_offline_repro.sh FULL_COMMIT VENDOR_DIR SHA256SUMS EXPECTED_INVENTORY_SHA ABS_CARGO' >&2
    exit 64
fi
commit=$1; vendor_dir=$2; inventory=$3; expected=$4; cargo_bin=$5
[[ $commit =~ ^[0-9a-f]{40}$ && $expected =~ ^[0-9a-f]{64}$ && $vendor_dir == /* && $inventory == /* && $cargo_bin == /* ]] || exit 64
[[ -d "$vendor_dir" && -f "$inventory" && -x "$cargo_bin" ]] || { echo 'Offline vendored dependency input or pinned installed Cargo is missing'; exit 65; }
[[ "$cargo_bin" != */.cargo/bin/cargo ]] || { echo 'Use the actual installed toolchain binary, not a Rustup shim'; exit 65; }
export LC_ALL=C
root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
scratch="$(mktemp -d "${RUNNER_TEMP:-${TMPDIR:-/tmp}}/hypha-ebur128-offline.XXXXXXXX")"
printf 'output=%s\n' "$scratch"
# Compare the SHA, content of every file and the complete path set. Use a
# private authenticated copy, not the ambient Cargo registry or online fallback.
python3 - "$vendor_dir" "$inventory" "$expected" "$scratch" <<'PY'
import hashlib, json, re, shutil, sys
from pathlib import Path, PurePosixPath
root, manifest, expected, tmp = Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3], Path(sys.argv[4])
def hash_bytes(b):
    return hashlib.sha256(b).hexdigest()
raw = manifest.read_bytes()
assert hash_bytes(raw) == expected, "inventory SHA mismatch"
wanted = {}
for line in raw.decode('utf-8').splitlines():
    m = re.fullmatch(r"([0-9a-f]{64})  (.+)", line)
    assert m, "invalid inventory line"
    h, name = m.groups()
    p = PurePosixPath(name)
    assert name == str(p) and not p.is_absolute() and '..' not in p.parts and name not in wanted
    wanted[name] = h
entries = list(root.rglob('*'))
assert not root.is_symlink() and all(not v.is_symlink() for v in entries), "unexpected symlink"
found = {v.relative_to(root).as_posix() for v in entries if v.is_file()}
assert wanted and found == set(wanted), "directory differs from pinned inventory"
dest = tmp / 'registry-vendor'
for name,h in wanted.items():
    data = (root / name).read_bytes()
    assert hash_bytes(data) == h, f"source changed: {name}"
    out = dest / name
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(data)
assert any(p.name == '.cargo-checksum.json' for p in dest.rglob('.cargo-checksum.json')), "not a Cargo vendor directory"
home = tmp / 'cargo-home'
home.mkdir()
(home / 'config.toml').write_text('[net]\noffline = true\n[source.crates-io]\nreplace-with = "authenticated-vendor"\n[source.authenticated-vendor]\ndirectory = '+json.dumps(str(dest))+'\n')
PY
export CARGO_HOME="$scratch/cargo-home" CARGO_NET_OFFLINE=true
unset RUSTC_WRAPPER RUSTC_WORKSPACE_WRAPPER CARGO_BUILD_TARGET
export RUSTC="$(dirname "$cargo_bin")/rustc"
export RUSTDOC="$(dirname "$cargo_bin")/rustdoc"
[[ -x "$RUSTC" && -x "$RUSTDOC" ]] || { echo 'Installed target toolchain incomplete'; exit 65; }
asset=test_signals/S-1_1kHz_sine_m6dBFS_10s.wav
expected_wav=5e526afe85549fe7daeace8824696f6b1adf7238273cd30e7132f87c8ea77a1d
sha_file() { python3 -c 'import hashlib,sys;print(hashlib.sha256(open(sys.argv[1],"rb").read()).hexdigest())' "$1"; }
printf 'commit=%s\nvendor_inventory_sha256=%s\nfixture_sha256=%s\n' "$commit" "$expected" "$expected_wav" >"$scratch/source.txt"
"$cargo_bin" --version >>"$scratch/source.txt"
"$RUSTC" --version >>"$scratch/source.txt"
for mode in implicit explicit; do
    dst="$scratch/$mode"; mkdir "$dst"
    git -C "$root" archive "$commit" vendor/ebur128 "$asset" | tar -x -f - -C "$dst"
    [[ "$(sha_file "$dst/$asset")" == "$expected_wav" ]]
    (
      cd "$dst/vendor/ebur128"
      [[ ! -e Cargo.lock ]]
      export CARGO_TARGET_DIR="$dst/target"
      if [[ "$mode" = explicit ]]; then
        "$cargo_bin" generate-lockfile --offline 2>&1 | tee "$dst/resolver.txt"
        sha_file Cargo.lock > "$dst/before.sha"
        "$cargo_bin" test --offline --frozen --release --lib -- --list 2>&1 | tee "$dst/list.txt"
      else
        # This arm is initially lock-free. Listing materializes its offline
        # lock in this scratch tree (Cargo cannot run tests with no resolution).
        "$cargo_bin" test --offline --release --lib -- --list 2>&1 | tee "$dst/list.txt"
        sha_file Cargo.lock > "$dst/before.sha"
      fi
      : > "$dst/test-status.txt"
      for spec in '5 0 ebur128::cached_window::tests::' '9 1 ebur128::cached_summary::tests::' '3 0 ebur128::gating_sums::tests::' '2 0 ebur128::tests::lra_'; do
        read -r count ignored prefix <<<"$spec"
        wave="$dst/${prefix//:/_}.txt"
        awk -v p="$prefix" 'index($0,p)==1 && /: test$/ { ++n } END { print n+0 }' "$dst/list.txt" | grep -xq "$((count + ignored))"
        "$cargo_bin" test --offline --frozen --release --lib "$prefix" -- --nocapture 2>&1 | tee "$wave"
        grep -q "^test result: ok\. $count passed; 0 failed; $ignored ignored;" "$wave"
        awk -v p="$prefix" '/^test / && index($0,p)>0 && / \.\.\. ok$/ { print }' "$wave" | sort >> "$dst/test-status.txt"
      done
      [[ "$(wc -l < "$dst/test-status.txt" | tr -d ' ')" == 19 ]]
      cmp "$dst/before.sha" <(sha_file Cargo.lock)
      cp Cargo.lock "$dst/oracle-lock.txt"
    )
done
cmp "$scratch/implicit/oracle-lock.txt" "$scratch/explicit/oracle-lock.txt"
cmp "$scratch/implicit/test-status.txt" "$scratch/explicit/test-status.txt"
printf 'MATCHED_LOCK_AND_19_TEST_RECEIPTS\n'
