#!/usr/bin/env bash
# Verify that the JUCE submodule working tree contains exactly Kirin Hypha's
# tracked local patch stack and nothing else.
#
# --applied-count prints how many patches from the start of the stack the tree holds exactly
# (0 for an unpatched tree) and fails when it matches no prefix. apply_juce_patches.sh uses it
# to bring a checkout built before a patch was appended up to the whole stack.
set -euo pipefail
MODE="verify"
case "${1:-}" in
  "") ;;
  --applied-count) MODE="count" ;;
  *) echo "usage: $0 [--applied-count]" >&2; exit 2 ;;
esac
cd "$(dirname "$0")/.."
ROOT="$PWD"
# KIRIN_JUCE_DIR：試験が手つかずの JUCE の写しを指すときだけ（scripts/test_juce_patch_state.sh）。
JUCE_DIR="${KIRIN_JUCE_DIR:-juce_shell/JUCE}"
EXPECTED_HEAD="4f43011b96eb0636104cb3e433894cda98243626"

EXPECTED_FILES=(
  "modules/juce_audio_formats/codecs/juce_CoreAudioFormat.cpp"
  "modules/juce_audio_formats/codecs/juce_WindowsMediaAudioFormat.cpp"
  "modules/juce_audio_formats/codecs/juce_FlacAudioFormat.cpp"
  "modules/juce_audio_basics/audio_play_head/juce_AudioPlayHead.h"
  "modules/juce_audio_plugin_client/juce_audio_plugin_client_AAX.cpp"
  "modules/juce_audio_plugin_client/juce_audio_plugin_client_AU_1.mm"
  "modules/juce_audio_plugin_client/juce_audio_plugin_client_VST3.cpp"
  "modules/juce_audio_processors/processors/juce_AudioProcessor.h"
  "modules/juce_audio_processors/processors/juce_AudioProcessorEditor.h"
  "modules/juce_gui_basics/native/juce_Windowing_mac.mm"
  "modules/juce_gui_basics/native/juce_Windowing_windows.cpp"
  "modules/juce_gui_extra/juce_gui_extra.h"
)

PATCHES=(
  "0001-macos15-sdk-cgwindowlistcreateimage-bypass.patch::"
  "0002-drop-webkit-osxframework-from-juce-gui-extra.patch::"
  "0003-au-preferred-channel-layout-tags-for-logic-mono.patch::--unidiff-zero --ignore-whitespace"
  "0004-au-clock-provenance.patch::--unidiff-zero --ignore-whitespace"
  "0005-host-presentation-clock.patch::--unidiff-zero --ignore-whitespace"
  "0006-vst3-component-id-continuity.patch::--unidiff-zero --ignore-whitespace"
  "0007-vst3-host-component-activation.patch::--unidiff-zero --ignore-whitespace"
  "0008-raw-auxiliary-sample-clock.patch::--unidiff-zero --ignore-whitespace"
  "0009-aax-delay-compensation-state.patch::--unidiff-zero --ignore-whitespace"
  "0010-aax-instance-group.patch::--unidiff-zero --ignore-whitespace"
  "0011-aax-engine-clock.patch::--unidiff-zero --ignore-whitespace"
  "0012-au-studio-one-window-relayout.patch::--unidiff-zero --ignore-whitespace"
  "0013-vst3-custom-editor-size-constraint.patch::--ignore-whitespace"
  "0014-au-reset-transport-evidence.patch::--ignore-whitespace"
  "0015-vst3-host-offered-escape.patch::--ignore-whitespace"
  "0016-au-transport-report-presence.patch::--ignore-whitespace"
  "0017-au-host-identifier-observation.patch::--unidiff-zero --ignore-whitespace"
  "0018-windows-dxgi-enumeration-failure.patch::--ignore-whitespace"
  "0019-aax-stopped-selection-proof.patch::--ignore-whitespace"
  "0020-vst3-native-stop-context.patch::--ignore-whitespace"
  "0021-flac-refuse-declared-short-decode.patch::--ignore-whitespace"
  "0022-platform-decoder-real-eof-length.patch::--ignore-whitespace"
)

die() {
  echo "error: $*" >&2
  exit 1
}

require_file_in_expected_set() {
  local needle="$1"
  local expected
  for expected in "${EXPECTED_FILES[@]}"; do
    [[ "$needle" == "$expected" ]] && return 0
  done
  die "unexpected JUCE submodule change: ${needle}"
}

[[ -d "$JUCE_DIR" ]] || die "missing ${JUCE_DIR}; initialize submodules first"
[[ -d "$JUCE_DIR/.git" || -f "$JUCE_DIR/.git" ]] || die "${JUCE_DIR} is not a git checkout"

head_sha="$(git -C "$JUCE_DIR" rev-parse HEAD)"
[[ "$head_sha" == "$EXPECTED_HEAD" ]] \
  || die "JUCE HEAD mismatch: expected ${EXPECTED_HEAD}, got ${head_sha}"

staged_files=()
while IFS= read -r path; do
  [[ -n "$path" ]] && staged_files+=("$path")
done < <(git -C "$JUCE_DIR" diff --cached --name-only)
if (( ${#staged_files[@]} )); then
  printf 'error: staged changes inside JUCE submodule are not allowed:\n' >&2
  printf '  %s\n' "${staged_files[@]}" >&2
  exit 1
fi

untracked_files=()
while IFS= read -r path; do
  [[ -n "$path" ]] && untracked_files+=("$path")
done < <(git -C "$JUCE_DIR" ls-files --others --exclude-standard)
if (( ${#untracked_files[@]} )); then
  printf 'error: untracked files inside JUCE submodule are not allowed:\n' >&2
  printf '  %s\n' "${untracked_files[@]}" >&2
  exit 1
fi

dirty_files=()
while IFS= read -r path; do
  [[ -n "$path" ]] && dirty_files+=("$path")
done < <(git -C "$JUCE_DIR" diff --name-only)
# macOS の /bin/bash 3.2 は、set -u のとき空の配列の展開で止まる（手つかずの JUCE で 0 を数えられなかった）。
for dirty in ${dirty_files[@]+"${dirty_files[@]}"}; do
  require_file_in_expected_set "$dirty"
done

tmp_dir="$(mktemp -d "${TMPDIR:-/tmp}/kirin-juce-patch-state.XXXXXX")"
cleanup() {
  rm -rf "$tmp_dir"
}
trap cleanup EXIT

expected_tree="$tmp_dir/expected"
mkdir -p "$expected_tree"
# The full tracked tree is checked above for staged, untracked or unexpected dirty files.
# Reconstruct only the allowed patch targets; copying all JUCE files adds I/O without
# strengthening the byte comparison below.
git -C "$JUCE_DIR" checkout-index --prefix="$expected_tree/" -- "${EXPECTED_FILES[@]}"

apply_to_expected() {
  local patch="${1%%::*}"
  local flags="${1#*::}"
  # The extracted tree is independent, including when TMPDIR is inside this checkout.
  # Discovering the parent repository silently skips diff --git paths outside its prefix.
  if [[ -n "$flags" ]]; then
    # shellcheck disable=SC2086
    (cd "$expected_tree" && GIT_CEILING_DIRECTORIES="$tmp_dir" git apply $flags "$ROOT/juce_shell/patches/$patch")
  else
    (cd "$expected_tree" && GIT_CEILING_DIRECTORIES="$tmp_dir" git apply "$ROOT/juce_shell/patches/$patch")
  fi
}

# The pinned JUCE checkout is CRLF while git-apply additions are LF. Compare logical content
# after removing CR so a harmless line-ending rewrite cannot masquerade as an untracked patch.
first_mismatch() {
  local expected
  for expected in "${EXPECTED_FILES[@]}"; do
    if ! cmp -s <(tr -d '\r' < "$expected_tree/$expected") <(tr -d '\r' < "$JUCE_DIR/$expected"); then
      echo "$expected"
      return
    fi
  done
}

if [[ "$MODE" == "count" ]]; then
  applied=-1
  if [[ -z "$(first_mismatch)" ]]; then applied=0; fi
  index=0
  for patch_spec in "${PATCHES[@]}"; do
    index=$((index + 1))
    apply_to_expected "$patch_spec"
    if [[ -z "$(first_mismatch)" ]]; then applied=$index; fi
  done
  (( applied >= 0 )) || die "JUCE files match no prefix of the tracked patch stack"
  echo "$applied"
  exit 0
fi

for patch_spec in "${PATCHES[@]}"; do
  apply_to_expected "$patch_spec"
done

mismatch="$(first_mismatch)"
[[ -z "$mismatch" ]] || die "JUCE file does not match tracked patch stack: ${mismatch}"

echo "JUCE patch state OK: upstream ${EXPECTED_HEAD} + ${#PATCHES[@]} tracked patches"
