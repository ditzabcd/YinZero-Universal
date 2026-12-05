#!/system/bin/sh
MODDIR=${0%/*}
BIN="$MODDIR/system/bin/yinzerod"

if [ -x "$BIN" ]; then
  "$BIN" action --moddir "$MODDIR"
  "$BIN" status --moddir "$MODDIR"
else
  echo "yinzerod binary not found in $MODDIR/system/bin"
  exit 1
fi
exit 0
