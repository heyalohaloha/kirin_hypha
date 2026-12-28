#!/bin/sh
# Read-only fixtures on a detached local source copy. With no --run, only list.
set -eu
expected=eb60c8877130c9b9e314e67eed3f7a15a4976465
mode=--list
if [ "$#" -gt 0 ]; then mode=$1; fi
case "$mode" in
  --list|--run) ;;
  *) printf '%s\n' 'Usage: sh scripts/n1083_fixed_node_checks.sh [--list|--run]' >&2; exit 2 ;;
esac
set -- \
  scripts/check_itu_file_i_document_scope.test.mjs \
  scripts/check_n877_release_docs.test.mjs \
  scripts/check_n887_ui_copy_docs.test.mjs \
  scripts/check_v33z53_release_note_scope.test.mjs
if [ "$mode" = --list ]; then printf '%s\n' "$@"; exit 0; fi
[ "$(git rev-parse --verify HEAD)" = "$expected" ] || { printf '%s\n' 'Use the fixed v33z301 source copy.' >&2; exit 2; }
[ -z "$(git status --porcelain --untracked-files=no)" ] || { printf '%s\n' 'Use an unchanged tracked checkout.' >&2; exit 2; }
exec node --test "$@"
