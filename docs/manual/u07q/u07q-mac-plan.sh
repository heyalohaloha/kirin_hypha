#!/usr/bin/env bash
set -euo pipefail
usage() {
  echo "Usage: HYPHA_U07Q_EXPECTED=<commit> $0 plan|build <source-root> <fresh-build-root> arm64|x86_64 [aax-sdk]" >&2
  exit 2
}
[[ $# -eq 4 || $# -eq 5 ]] || usage
mode=$1 sourceRoot=$2 buildRoot=$3 arch=$4 aaxSdk=${5:-}
expected=${HYPHA_U07Q_EXPECTED:-}
[[ "$expected" =~ ^[0-9a-f]{40}$ ]] || usage
case "$mode" in plan|build) ;; *) usage;; esac
case "$arch" in arm64|x86_64) ;; *) echo "Use the DAW's one native slice" >&2; exit 2;; esac
for p in "$sourceRoot" "$buildRoot"; do
  [[ "$p" == /* && "$p" != / && "$p" != *'/../'* && "$p" != */.. ]] || exit 2
done
[[ "$sourceRoot" != "$buildRoot" && "$buildRoot/" != "$sourceRoot/"* && "$sourceRoot/" != "$buildRoot/"* ]] || exit 2
options=(-DKIRIN_HYPHA_U07Q=ON -DKIRIN_HYPHA_APP_REF_TRIAL=OFF -DKIRIN_HYPHA_AAX_DISTRIBUTION_BUILD=OFF -DKIRIN_HYPHA_BUILD_UI_RENDER_TESTS=ON
         -DCMAKE_BUILD_TYPE=Release "-DCMAKE_OSX_ARCHITECTURES=$arch")
if [[ -n "$aaxSdk" ]]; then
  options+=("-DKIRIN_HYPHA_AAX_SDK_PATH=$aaxSdk" -DKIRIN_HYPHA_AAX_SDK_LICENSE_CONFIRMED=ON
            -DKIRIN_HYPHA_REQUIRE_AAX=ON -DKIRIN_HYPHA_AAX_DISTRIBUTION_BUILD=OFF)
fi
configure=(cmake -S "$sourceRoot/juce_shell" -B "$buildRoot" "${options[@]}")
build=(cmake --build "$buildRoot" --config Release)
checks=(ctest --test-dir "$buildRoot" -C Release -R '^kirin_u07q_(clock|taps|bridge)$' --output-on-failure)
if [[ "$mode" == plan ]]; then
  printf 'candidate (plan only; not checked out or run): %s\n' "$expected"
  for name in configure build checks; do
    case "$name" in configure) cmd=("${configure[@]}");; build) cmd=("${build[@]}");; checks) cmd=("${checks[@]}");; esac
    printf '%s:' "$name"; printf ' %q' "${cmd[@]}"; printf '\n'
  done
  exit 0
fi
[[ "$(uname -s)" == Darwin ]] || exit 2
[[ -n "${KIRIN_U07Q_TEST_MAC_LABEL:-}" && "${KIRIN_U07Q_TEST_MAC_LABEL:-}" =~ ^(new-mac|old-imac)$ ]] || {
  echo "Do not build on the Main Mac; select the designated verification Mac." >&2; exit 2;
}
[[ -z "${KIRIN_U07Q_REFUSE_HOSTNAME:-}" || "$(hostname)" != "$KIRIN_U07Q_REFUSE_HOSTNAME" ]] || exit 2
[[ ! -e "$buildRoot" && ! -L "$buildRoot" ]] || { echo "Choose a fresh private build root" >&2; exit 2; }
[[ "$(git -C "$sourceRoot" rev-parse --verify HEAD)" == "$expected" ]] || exit 2
[[ -z "$(git -C "$sourceRoot" status --porcelain --untracked-files=no)" ]] || exit 2
[[ -z "$aaxSdk" || ( -d "$aaxSdk" && "${KIRIN_U07Q_AAX_SDK_APPROVED:-}" == yes ) ]] || exit 2
"${configure[@]}"
"${build[@]}"
"${checks[@]}"
printf '%s\n' "Use the single exact private build. Do not move its U07Q dylib."
