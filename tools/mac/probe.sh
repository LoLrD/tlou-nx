#!/usr/bin/env bash
set -euo pipefail

source "$(dirname "${BASH_SOURCE[0]}")/../game.sh"
source "$ROOT/tools/mac/queues.sh"
PROBE="$(dirname "$ROOT")/probe"
TRANSLATED="^(base/recomp/|games/[^/]*/config/(replaced|idle|patches|ordered|plain|marks)\.txt$)"

usage() {
  echo "probe.sh NAME PATCH|none [what run.sh takes]: try a patch in $PROBE and take it out again" >&2
  echo "probe.sh --refresh: bring $PROBE to the last commit and the last build of $ROOT" >&2
  exit 2
}

fail() {
  echo "$1" >&2
  exit 1
}

reset() {
  git -C "$PROBE" reset -q --hard
  git -C "$PROBE" clean -fdq
}

copy_sources() {
  local item
  for item in "$PROBE"/* "$PROBE/.git" "$PROBE/.gitignore"; do
    [ "$(basename "$item")" = out ] || rm -rf "$item"
  done
  for item in "$ROOT"/* "$ROOT/.git" "$ROOT/.gitignore"; do
    [ "$(basename "$item")" = out ] || cp -cRp "$item" "$PROBE/"
  done
  git -C "$PROBE" remote set-url --push origin "the-probe-gives-patches-only"
  git -C "$PROBE" checkout -q --detach
}

copy_builds() {
  local item
  mkdir -p "$PROBE/out/runs" "$PROBE/out/shader" "$PROBE/out/shaders" "$PROBE/out/user"
  rm -rf "$PROBE/out/mac"
  cp -cRp "$ROOT/out/mac" "$PROBE/out/"
  cp -cp "$ROOT/out/shader/libgcn_recompiler.a" "$ROOT/out/shader/gcn_build_id.h" "$ROOT/out/shader/checked" "$PROBE/out/shader/"
  for item in all.bin shaders.bin states.xz; do
    [ ! -f "$ROOT/out/shaders/$item" ] || cp -cp "$ROOT/out/shaders/$item" "$PROBE/out/shaders/"
  done
  [ -d "$PROBE/out/user/metal" ] || cp -cRp "$USER_DATA/metal" "$PROBE/out/user/"
}

refresh() {
  [ -z "$(git -C "$ROOT" status --porcelain)" ] || fail "commit the changes of $ROOT first"
  run_queue "refresh the probe folder"
  mkdir -p "$PROBE"
  copy_sources
  copy_builds
  echo "$PROBE is at $(git -C "$PROBE" log --oneline -1)"
}

saves_take() {
  local saves="${SAVES:-$USER_DATA/save}"
  [ -d "$saves" ] || fail "no saves in $saves"
  rm -rf "$PROBE/out/user/save"
  cp -cRp "$saves" "$PROBE/out/user/save"
  cp -cp "$USER_DATA/$APP.toml" "$PROBE/out/user/"
}

patch_check() {
  [ -f "$1" ] || fail "no patch $1"
  [ -n "${TRANSLATE:-}" ] || ! git apply --numstat "$1" | cut -f3 | grep -Eq "$TRANSLATED" ||
    fail "$1 changes the translation of the game code: agree on it, then TRANSLATE=1"
}

try() {
  local name="$1" patch="$2"
  shift 2
  if [ "$patch" != none ]; then
    patch="$(cd "$(dirname "$patch")" && pwd)/$(basename "$patch")"
    patch_check "$patch"
  fi
  [ -d "$PROBE/.git" ] || fail "no $PROBE, make it with probe.sh --refresh"
  [ -z "${STEPS:-}" ] || STEPS="$(cd "$(dirname "$STEPS")" && pwd)/$(basename "$STEPS")"
  run_queue "probe $GAME $name"
  trap 'reset; heavy_unlock' EXIT
  reset
  cd "$PROBE"
  [ "$patch" = none ] || git apply "$patch"
  saves_take
  GENERATE=1 tools/mac/build.sh mac
  if [ -n "${STEPS:-}" ]; then
    bash "$STEPS" "$name" "$@"
  else
    tools/mac/run.sh "$name" "$@"
  fi
  echo "journal: $PROBE/out/runs/$name/stdout.txt"
}

main() {
  [ "$ROOT" != "$PROBE" ] || fail "run the probe.sh of the main folder"
  case "${1:-}" in
    --refresh) refresh ;;
    "" | -*) usage ;;
    *) [ $# -ge 2 ] || usage; try "$@" ;;
  esac
}

main "$@"
