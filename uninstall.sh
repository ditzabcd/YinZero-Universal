#!/system/bin/sh
exec >/dev/null 2>&1
MODDIR=${0%/*}
if [ -x "$MODDIR/bin/yinzerod" ]; then
  exec "$MODDIR/bin/yinzerod" uninstall --moddir "$MODDIR"
fi
# Fixed, module-owned state only; mount teardown belongs to the manager.
rm -rf /data/adb/yinzero
