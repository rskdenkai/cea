# Bash entry point for build.ps1: ./build.sh [--target ...] [--config Debug|Release].
# Relive / the x86 launcher need CEA_MINGW32_ROOT.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
if command -v cygpath >/dev/null 2>&1; then
  WIN_SCRIPT="$(cygpath -w "$ROOT/build.ps1")"
else
  WIN_SCRIPT="$(cd "$ROOT" && pwd -W 2>/dev/null || echo "$ROOT")/build.ps1"
  WIN_SCRIPT="${WIN_SCRIPT//\//\\}"
fi

if [[ ! -f "$ROOT/build.ps1" ]]; then
  echo "build.ps1 not found in $ROOT" >&2
  exit 1
fi

TARGET="All"
CONFIG="Debug"
while [[ $# -gt 0 ]]; do
  case "$1" in
    --target|-Target|-t) TARGET="$2"; shift 2 ;;
    --config|-Config|-c) CONFIG="$2"; shift 2 ;;
    --target=*|-Target=*) TARGET="${1#*=}"; shift ;;
    --config=*|-Config=*) CONFIG="${1#*=}"; shift ;;

    -h|--help)
      echo "Usage: ./build.sh [--target All|Win32|Relive|Modern|WinUI|Final] [--config Debug|Release]"
      exit 0 ;;
    *) echo "Unknown argument: $1" >&2; exit 1 ;;
  esac
done

echo "==> build.ps1 -Target $TARGET -Config $CONFIG"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$WIN_SCRIPT" \
  -Target "$TARGET" -Config "$CONFIG"
