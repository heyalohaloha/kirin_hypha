#!/usr/bin/env bash
# Narrow vendor-fork LRA unit proof; no use of network or mutable original cache.
set -euo pipefail
if [[ $# -ne 4 ]]; then
  echo "usage: $0 SOURCE_REPOSITORY EXACT_SOURCE_COMMIT READ_ONLY_CRATE_CACHE_ABSENT_NETWORK NEW_PROOF_DIRECTORY" >&2
  exit 2
fi
repo=$1
base=$2
cache=$(cd "$3" && pwd -P)
requested=$4
[[ "$base" =~ ^[0-9a-f]{40}$ ]] || { echo "commit must be exact" >&2; exit 2; }
[[ "$(git -C "$repo" rev-parse "$base^{commit}")" == "$base" ]]
# The authorised operator pins already installed native binaries, not a
# rustup shim that might download a missing toolchain before Cargo starts.
: "${CARGO_OFFLINE_BIN:?provide an installed toolchain cargo binary}"
: "${RUSTC_OFFLINE_BIN:?provide the same installed toolchain rustc binary}"
[[ "$CARGO_OFFLINE_BIN" == /*/bin/cargo && "$RUSTC_OFFLINE_BIN" == /*/bin/rustc
   && "${CARGO_OFFLINE_BIN%/cargo}" == "${RUSTC_OFFLINE_BIN%/rustc}"
   && -x "$CARGO_OFFLINE_BIN" && -x "$RUSTC_OFFLINE_BIN"
   && ! -L "$CARGO_OFFLINE_BIN" && ! -L "$RUSTC_OFFLINE_BIN" ]] || exit 2
# No files in a live workspace are overwritten. The proof directory stays for readback.
mkdir -- "$requested"
scratch=$(cd "$requested" && pwd -P)
export LC_ALL=C
git -C "$repo" archive "$base" vendor/ebur128 Cargo.lock | tar -xf - -C "$scratch"
cd "$scratch"
python3 - "$cache" <<'PY'
import hashlib
from pathlib import Path, PurePosixPath
import json
import re
import sys
import tarfile

root = Path.cwd()
src = root / "vendor/ebur128"
cache = Path(sys.argv[1])
by_version = {"bitflags": "1.3.2", "dasp_frame": "0.11.0",
              "dasp_sample": "0.11.0", "smallvec": "1.15.1"}
source = "registry+https://github.com/rust-lang/crates.io-index"
old_lock = (root / "Cargo.lock").read_text(encoding="utf-8")
assert "[package]" in (src / "Cargo.toml").read_text(encoding="utf-8")
manifest = """[workspace]

[package]
name = "ebur128"
version = "0.1.10"
edition = "2018"
autotests = false
autoexamples = false
autobenches = false
autobins = false

[lib]
path = "src/lib.rs"

[profile.dev]
opt-level = 1

[features]
c-tests = []
internal-tests = []
capi = []
precision-true-peak = []
reference-tests = []

[dependencies]
""" + "".join(f'{k} = "={v}"\n' for k, v in by_version.items())
(src / "Cargo.toml").write_text(manifest, encoding="utf-8")

need = ("lra_has_100ms_sliding_windows_at_two_transients",
        "lra_bounded_history_does_not_create_or_keep_phantom_entries")
path = src / "src/ebur128.rs"
original = path.read_text(encoding="utf-8")
head, tests = original.split("#[cfg(test)]\nmod tests {", 1)
extracts = []
for name in need:
    opening = f"    #[test]\n    fn {name}() {{\n"
    assert tests.count(opening) == 1, f"test missing or duplicated: {name}"
    body = tests.split(opening, 1)[1].split("\n    }\n", 1)[0]
    assert f"{name}()" not in body
    extracts.append(opening + body + "\n    }\n")
path.write_text(head + "#[cfg(test)]\nmod tests {\n    use super::*;\n"
                + "\n".join(extracts) + "}\n", encoding="utf-8")
# Remove unrelated test modules in the scratch copy only. Keep helper methods
# on History that are needed by the exact two LRA tests, under their original cfg(test).
for name, suffix in {
    "lib.rs": "pub mod tests {",
    "utils.rs": "pub mod tests {",
    "filter.rs": "mod tests {",
    "history.rs": "mod tests {",
    "interp.rs": "mod c_tests {",
    "true_peak.rs": "mod tests {",
    "cached_summary.rs": '#[path = "cached_summary_tests.rs"]\nmod tests;',
    "cached_window.rs": '#[path = "cached_window_tests.rs"]\nmod tests;',
}.items():
    p = src / "src" / name
    text = p.read_text(encoding="utf-8")
    marker = "#[cfg(test)]\n" + suffix
    assert text.count(marker) == 1, f"unexpected test module in {name}"
    p.write_text(text.replace(marker, "#[cfg(any())]\n" + suffix, 1), encoding="utf-8")

blocks = ['# Narrow reproducible LRA lock projected from the fixed source Cargo.lock.\nversion = 3\n',
          '[[package]]\nname = "ebur128"\nversion = "0.1.10"\ndependencies = [\n'
          + "".join(f' "{name}",\n' for name in by_version) + ']\n']
pins = {}
for name, version in by_version.items():
    marker = f'name = "{name}"\nversion = "{version}"\n'
    rows = [q for q in old_lock.split("[[package]]\n") if q.startswith(marker)]
    assert len(rows) == 1, (name, "not pinned in the fixed source")
    block = rows[0].rstrip() + "\n"
    assert f'source = "{source}"\n' in block
    checksum = re.search(r'^checksum = "([0-9a-f]{64})"$', block, re.M).group(1)
    prefix = f"{name}-{version}"
    files = list(cache.glob(f"*/{prefix}.crate"))
    direct = cache / f"{prefix}.crate"
    if direct.is_file():
        files.append(direct)
    files = sorted(set(files))
    matches = [f for f in files if f.is_file() and hashlib.sha256(f.read_bytes()).hexdigest() == checksum]
    if not matches:
        raise SystemExit(f"Missing exact verified cache: {prefix}.crate sha256={checksum}; no download was attempted")
    store = root / "crate-sources" / prefix
    store.mkdir(parents=True)
    items = {}
    with tarfile.open(matches[0], "r:gz") as tf:
        for member in tf:
            parts = PurePosixPath(member.name).parts
            if not parts or parts[0] != prefix or ".." in parts or not (member.isdir() or member.isfile()):
                raise SystemExit(f"Unexpected cached member in {prefix}")
            if member.isdir():
                continue
            rel = "/".join(parts[1:])
            if not rel or rel in items or rel == ".cargo-checksum.json":
                raise SystemExit(f"Unexpected cached path in {prefix}: {rel}")
            out = store / rel
            out.parent.mkdir(parents=True, exist_ok=True)
            data = tf.extractfile(member).read()
            out.write_bytes(data)
            items[rel] = hashlib.sha256(data).hexdigest()
    (store / ".cargo-checksum.json").write_text(json.dumps({"files": items, "package": checksum}),
                                                encoding="utf-8")
    blocks.append("[[package]]\n" + block)
    pins[prefix] = checksum

lock_bytes = "\n".join(blocks).encode()
(src / "Cargo.lock").write_bytes(lock_bytes)
(root / "retained-Cargo.lock").write_bytes(lock_bytes)
(root / "lra-cache-pins.json").write_text(json.dumps({
    "purpose": "isolated two LRA unit cases only",
    "cases": list(need),
    "input_source_lock_sha256": hashlib.sha256(old_lock.encode()).hexdigest(),
    "isolated_lock_sha256": hashlib.sha256(lock_bytes).hexdigest(),
    "archives": pins,
}, indent=2) + "\n", encoding="utf-8")
home = root / "isolated-cargo-home"
home.mkdir()
(home / "config.toml").write_text('[net]\noffline = true\n'
    '[source.crates-io]\nreplace-with = "verified-scratch"\n'
    '[source.verified-scratch]\ndirectory = '
    + json.dumps(str(root / "crate-sources")) + "\n", encoding="utf-8")
PY
export CARGO_HOME="$scratch/isolated-cargo-home"
export CARGO_TARGET_DIR="$scratch/target"
export CARGO_NET_OFFLINE=true
export RUSTC="$RUSTC_OFFLINE_BIN"
"$CARGO_OFFLINE_BIN" test --manifest-path "$scratch/vendor/ebur128/Cargo.toml" --offline --locked --lib lra_ -- --nocapture 2>&1 | tee "$scratch/lra-run.txt"
cmp "$scratch/retained-Cargo.lock" "$scratch/vendor/ebur128/Cargo.lock"
grep -Fx 'test ebur128::tests::lra_has_100ms_sliding_windows_at_two_transients ... ok' "$scratch/lra-run.txt"
grep -Fx 'test ebur128::tests::lra_bounded_history_does_not_create_or_keep_phantom_entries ... ok' "$scratch/lra-run.txt"
grep -E '^test result: ok\. 2 passed; 0 failed;' "$scratch/lra-run.txt"
