#!/system/bin/sh
MODDIR=${0%/*}
BIN="$MODDIR/system/bin/yinzerod"

(
  i=0
  until [ "$(getprop sys.boot_completed)" = "1" ]; do
    i=$((i + 1))
    [ "$i" -ge 90 ] && exit 0
    sleep 2
  done
  sleep 5
  if [ -x "$BIN" ]; then
    "$BIN" service --moddir "$MODDIR"
  fi
) </dev/null >/dev/null 2>&1 &

exit 0
