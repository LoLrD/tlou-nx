ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
GAME="${GAME:-$(cat "$ROOT/games/default.txt")}"
[ ! -f "$ROOT/../local.env" ] || source "$ROOT/../local.env"
export LOCKS="${LOCKS:-$ROOT/../locks}" NEIGHBOURS="${NEIGHBOURS:-}"
export WITH_MEASURE="${WITH_MEASURE:-0}"
GAME_FOLDER="$ROOT/games/$GAME"
source "$GAME_FOLDER/game.env"
DATA="$ROOT/../$DATA"
DISC_DATA="${DISC_DATA:-$DATA/$DISC}"
PACKED="${PACKED:-$DATA/packed}"
PACKED_LIST="$DATA/packed.txt"
USER_DATA="$DATA/user"
[ ! -d "$ROOT/out/user" ] || USER_DATA="$ROOT/out/user"

clone() {
  case "$(uname)" in
    Darwin) cp -c "$@" ;;
    *) cp "$@" ;;
  esac
}

built_as() {
  local usual="plain none"
  [ "$1" != switch ] || usual="guided all"
  BUILT_WAY="${WAY:-${usual% *}}" BUILT_LTO="${LTO:-none}"
  [ -n "${LTO:-}" ] || [ "$BUILT_WAY" != "${usual% *}" ] || BUILT_LTO="${usual#* }"
  BUILT="out/$1"
  [ "$BUILT_WAY $BUILT_LTO" = "$usual" ] || BUILT="$BUILT-$BUILT_WAY"
  [ "$BUILT_WAY $BUILT_LTO" = "$usual" ] || [ "$BUILT_LTO" = none ] || BUILT="$BUILT-lto-$BUILT_LTO"
}
built_as switch
export OUT_SWITCH="$ROOT/$BUILT"
