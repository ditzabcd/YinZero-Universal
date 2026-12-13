#!/system/bin/sh
MODDIR=${0%/*}
if [ ! -x "$MODDIR/bin/yinzerod" ]; then
  echo "YinZero: native binary missing or not executable. Reinstall the module."
  exit 1
fi
exec "$MODDIR/bin/yinzerod" action --moddir "$MODDIR"
