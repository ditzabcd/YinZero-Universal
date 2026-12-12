#!/system/bin/sh
exec >/dev/null 2>&1
MODDIR=${0%/*}
if [ -e "$MODDIR/disable" ] || [ -e "$MODDIR/remove" ]; then exit 0; fi
[ -x "$MODDIR/bin/yinzerod" ] || exit 0
exec "$MODDIR/bin/yinzerod" post-fs-data --moddir "$MODDIR"
