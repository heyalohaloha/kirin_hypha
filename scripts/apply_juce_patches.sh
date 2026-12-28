#!/usr/bin/env bash
# Apply the local JUCE patches used by Kirin Hypha builds.
#
# The JUCE submodule stays pinned and uncommitted; these patches are applied
# at build time in local builds and CI.
set -euo pipefail
cd "$(dirname "$0")/.."

# A later patch may intentionally modify lines introduced by an earlier patch, making the
# earlier patch's reverse-check inconclusive. Accept the complete tracked stack up front.
if scripts/verify_juce_patch_state.sh >/dev/null 2>&1; then
  echo "==> JUCE tracked patch stack already applied — skipping"
  exit 0
fi

# A checkout built before a patch was appended holds the start of the stack. The reverse-check
# below cannot recognise an earlier patch whose lines a later one rewrote, so count the applied
# start exactly (the verifier's comparison) and apply only the rest, in order.
applied_prefix=0
if count="$(scripts/verify_juce_patch_state.sh --applied-count 2>/dev/null)"; then
  applied_prefix="$count"
  echo "==> JUCE holds the first ${applied_prefix} tracked patches"
fi

apply_patch_idempotent() {
  local label="$1"
  local patch="$2"
  shift 2
  local -a flags=("$@")

  if (( 10#${label} <= applied_prefix )); then
    echo "==> juce_shell/patches/${label} already applied — skipping"
    return 0
  fi
  echo "==> apply juce_shell/patches/${label} (idempotent)"
  (
    cd juce_shell/JUCE
    if (( ${#flags[@]} )); then
      local -a reverse_check=(git apply "${flags[@]}" --reverse --check "../patches/${patch}")
      local -a apply=(git apply "${flags[@]}" "../patches/${patch}")
    else
      local -a reverse_check=(git apply --reverse --check "../patches/${patch}")
      local -a apply=(git apply "../patches/${patch}")
    fi

    if "${reverse_check[@]}" 2>/dev/null; then
      echo "patches/${label} already applied — skipping"
    else
      "${apply[@]}"
      echo "patches/${label} applied"
    fi
  )
}

apply_patch_idempotent \
  "0001" \
  "0001-macos15-sdk-cgwindowlistcreateimage-bypass.patch"

apply_patch_idempotent \
  "0002" \
  "0002-drop-webkit-osxframework-from-juce-gui-extra.patch"

# B-139: 0003 is intentionally whitespace-tolerant because the JUCE AU wrapper
# source in the pinned submodule carries mixed line endings around this hunk.
apply_patch_idempotent \
  "0003" \
  "0003-au-preferred-channel-layout-tags-for-logic-mono.patch" \
  --unidiff-zero \
  --ignore-whitespace

apply_patch_idempotent \
  "0004" \
  "0004-au-clock-provenance.patch" \
  --unidiff-zero \
  --ignore-whitespace

apply_patch_idempotent \
  "0005" \
  "0005-host-presentation-clock.patch" \
  --unidiff-zero \
  --ignore-whitespace

apply_patch_idempotent \
  "0006" \
  "0006-vst3-component-id-continuity.patch" \
  --unidiff-zero \
  --ignore-whitespace

apply_patch_idempotent \
  "0007" \
  "0007-vst3-host-component-activation.patch" \
  --unidiff-zero \
  --ignore-whitespace

apply_patch_idempotent \
  "0008" \
  "0008-raw-auxiliary-sample-clock.patch" \
  --unidiff-zero \
  --ignore-whitespace

apply_patch_idempotent \
  "0009" \
  "0009-aax-delay-compensation-state.patch" \
  --unidiff-zero \
  --ignore-whitespace

apply_patch_idempotent \
  "0010" \
  "0010-aax-instance-group.patch" \
  --unidiff-zero \
  --ignore-whitespace

apply_patch_idempotent \
  "0011" \
  "0011-aax-engine-clock.patch" \
  --unidiff-zero \
  --ignore-whitespace

apply_patch_idempotent \
  "0012" \
  "0012-au-studio-one-window-relayout.patch" \
  --unidiff-zero \
  --ignore-whitespace

apply_patch_idempotent \
  "0013" \
  "0013-vst3-custom-editor-size-constraint.patch" \
  --ignore-whitespace

apply_patch_idempotent \
  "0014" \
  "0014-au-reset-transport-evidence.patch" \
  --ignore-whitespace

apply_patch_idempotent \
  "0015" \
  "0015-vst3-host-offered-escape.patch" \
  --ignore-whitespace

apply_patch_idempotent "0016" "0016-au-transport-report-presence.patch" --ignore-whitespace
apply_patch_idempotent "0017" "0017-au-host-identifier-observation.patch" --unidiff-zero --ignore-whitespace
apply_patch_idempotent "0018" "0018-windows-dxgi-enumeration-failure.patch" --ignore-whitespace
apply_patch_idempotent "0019" "0019-aax-stopped-selection-proof.patch" --ignore-whitespace
apply_patch_idempotent "0020" "0020-vst3-native-stop-context.patch" --ignore-whitespace

apply_patch_idempotent "0021" "0021-flac-refuse-declared-short-decode.patch" --ignore-whitespace

apply_patch_idempotent "0022" "0022-platform-decoder-real-eof-length.patch" --ignore-whitespace
