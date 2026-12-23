#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")" && pwd)"
VERSION="${1:-v2.3.2-opt1}"
FO2_BIN="${FO2_BIN:-$ROOT_DIR/prebuilt/fo2.aarch64}"
OUT_DIR="$ROOT_DIR/dist"
ZIP_NAME="FlatOut2-PortMaster-${VERSION}-R36S-ArchR.zip"

if [ ! -f "$FO2_BIN" ]; then
  echo "ERROR: fo2.aarch64 not found at $FO2_BIN" >&2
  echo "Place the upstream v2.3.2 fo2.aarch64 binary in prebuilt/fo2.aarch64 or set FO2_BIN=/path/to/fo2.aarch64" >&2
  exit 1
fi

# Strict safety check: refuse to package if copyrighted game data or personal saves exist in gamedata/
BAD_FILE=$(find "$ROOT_DIR/portmaster/flatout2/gamedata" -type f \
  ! -name 'PUT_YOUR_GAME_FILES_HERE.txt' \
  ! -name 'device.cfg' \
  ! -name 'options.cfg' | head -n 1 || true)
if [ -n "$BAD_FILE" ]; then
  echo "ERROR: Unexpected game/save file inside gamedata/: $BAD_FILE. Refusing to package!" >&2
  exit 1
fi

STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT

cp -a "$ROOT_DIR/portmaster/." "$STAGE/"
cp -p "$FO2_BIN" "$STAGE/flatout2/fo2.aarch64"
chmod +x "$STAGE/FlatOut 2.sh" "$STAGE/flatout2/fo2.aarch64" "$STAGE/flatout2/libfo2_d3d9opt.so"

mkdir -p "$OUT_DIR"
rm -f "$OUT_DIR/$ZIP_NAME" "$OUT_DIR/$ZIP_NAME.sha256"

(
  cd "$STAGE"
  zip -r -9 "$OUT_DIR/$ZIP_NAME" \
    "FlatOut 2.sh" \
    "FlatOut 2.png" \
    "flatout2" \
    -x "flatout2/shadercache/*" \
    -x "flatout2/log*.txt" \
    -x "flatout2/mem*.txt" \
    -x "flatout2/.run.lock" \
    -x "flatout2/gamedata/*.exe" \
    -x "flatout2/gamedata/*.dll" \
    -x "flatout2/gamedata/*.bfs" \
    -x "flatout2/gamedata/Savegame/*.sav"
)

(
  cd "$OUT_DIR"
  sha256sum "$ZIP_NAME" > "${ZIP_NAME}.sha256"
  cat "${ZIP_NAME}.sha256"
  ls -lh "$ZIP_NAME"
)
