#!/usr/bin/env bash
# B-082: universal (x86_64 + arm64) build of the Kirin Hypha JUCE AU+VST3 shells.
#
# Builds kirin_hypha_ffi for both Apple targets, lipos them into a universal staticlib,
# then configures + builds the JUCE PRE/POST shells universal into juce_shell/build-universal.
# Produces 4 universal bundles: KirinHypha{PRE,POST}.{component,vst3} (Release/AU, Release/VST3).
#
# engine(kirin_measure) calculation is unchanged -- this is a build/distribution-layer step.
# The dev loop (juce_shell/build, x86_64, host staticlib) is untouched.
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT="$PWD"
# Each invocation supplies an explicit input, including empty; cached keys never enable checking.
export KIRIN_HYPHA_UPDATE_PUBLIC_KEY_INPUT="${KIRIN_HYPHA_UPDATE_PUBLIC_KEY:-}"
node scripts/updates/update_key_binding.mjs key >/dev/null
# Contributor diagnostics use Rust stable. The formal coordinator qualifies runtime before calling this.

BUILD_JOBS="${CMAKE_BUILD_PARALLEL_LEVEL:-$(sysctl -n hw.ncpu 2>/dev/null || echo 2)}"
if [[ ! "$BUILD_JOBS" =~ ^[1-9][0-9]?$ ]] || (( BUILD_JOBS > 64 )); then
  echo "ERROR: CMAKE_BUILD_PARALLEL_LEVEL must be an integer from 1 to 64" >&2
  exit 1
fi
echo "==> cargo build kirin_hypha_ffi (both Apple architectures)"
cargo build --release -p kirin_hypha_ffi --target x86_64-apple-darwin --target aarch64-apple-darwin --locked

echo "==> lipo -> universal staticlib"
mkdir -p target/universal
lipo -create \
  "target/x86_64-apple-darwin/release/libkirin_hypha_ffi.a" \
  "target/aarch64-apple-darwin/release/libkirin_hypha_ffi.a" \
  -output "target/universal/libkirin_hypha_ffi.a"
lipo -info "target/universal/libkirin_hypha_ffi.a"

# B-091/B-135/B-139: apply local JUCE patches with the exact same flags used by CI.
bash scripts/apply_juce_patches.sh
bash scripts/verify_juce_patch_state.sh

echo "==> cmake configure (universal: x86_64;arm64 + universal staticlib)"
cmake -S juce_shell -B juce_shell/build-universal \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES="x86_64;arm64" \
  -DKIRIN_FFI_LIB="$ROOT/target/universal/libkirin_hypha_ffi.a" \
  -DKIRIN_HYPHA_APP_REF_TRIAL=ON

echo "==> cmake build (Release, universal)"
# Objects prepared ahead in this folder are reused only for the exact same clean commit, once.
# Any other state starts clean.
PREPARED="juce_shell/build-universal/.prepared-commit"
CLEAN_FIRST="--clean-first"
if [[ -f "$PREPARED" ]]; then
  prepared_commit="$(cat "$PREPARED")"
  if [[ "$prepared_commit" =~ ^[0-9a-f]{40}$ && "$prepared_commit" == "$(git rev-parse HEAD)" \
    && -z "$(git status --porcelain=v1 --untracked-files=all --ignore-submodules=dirty)" ]]; then
    CLEAN_FIRST=""
    echo "==> reusing objects prepared for $prepared_commit"
  fi
  rm -f "$PREPARED"
fi
cmake --build juce_shell/build-universal --config Release ${CLEAN_FIRST:+"$CLEAN_FIRST"} --parallel "$BUILD_JOBS"
cmake --build juce_shell/build-universal --config Release --target hypha_app_helper --parallel "$BUILD_JOBS"

for role in PRE POST; do
  plist="juce_shell/build-universal/KirinHypha${role}_artefacts/Release/AU/Kirin Hypha ${role}.component/Contents/Info.plist"
  # Dotted plist keys cannot be extracted with a dotted keypath; use the existing
  # PlistBuddy dictionary path, then verify the value instead of mere key presence.
  files_access="$(/usr/libexec/PlistBuddy -c 'Print :AudioComponents:0:resourceUsage:temporary-exception.files.all.read-write' "$plist")"
  if [[ "$files_access" != "true" ]]; then
    echo "ERROR: ${role} AU missing true files.all permission" >&2
    exit 1
  fi
done
node scripts/updates/update_key_binding.mjs mac-tree juce_shell/build-universal 4 >/dev/null

echo "==> universal bundles under juce_shell/build-universal/KirinHypha{PRE,POST}_artefacts/Release/"
