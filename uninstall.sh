#!/system/bin/sh
MODDIR=${0%/*}
BIN="$MODDIR/system/bin/yinzerod"

if [ -x "$BIN" ]; then
  "$BIN" uninstall --moddir "$MODDIR"
else
  rm -rf /data/adb/yinzero
fi
exit 0
