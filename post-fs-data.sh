#!/system/bin/sh
MODDIR=${0%/*}
BIN="$MODDIR/system/bin/yinzerod"

if [ -x "$BIN" ]; then
  "$BIN" post-fs-data --moddir "$MODDIR"
fi
exit 0
