#!/system/bin/sh
MODDIR="$(cd "${0%/*}" 2>/dev/null && pwd)"
[ -z "$MODDIR" ] && MODDIR="${0%/*}"
BIN="$MODDIR/system/bin/yinzerod"

echo "========================================="
echo " YinZero Universal — Action Runner"
echo "========================================="

if [ ! -x "$BIN" ] && command -v yinzerod >/dev/null 2>&1; then
  BIN="$(command -v yinzerod)"
fi

if [ -x "$BIN" ]; then
  "$BIN" action --moddir "$MODDIR" 2>&1
  rc=$?
  echo "-----------------------------------------"
  "$BIN" status --moddir "$MODDIR" 2>&1
  exit "$rc"
else
  echo "[ERROR] yinzerod binary not found at $MODDIR/system/bin/yinzerod"
  exit 1
fi
