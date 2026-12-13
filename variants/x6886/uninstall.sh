#!/system/bin/sh
exec >/dev/null 2>&1
MODDIR=${0%/*}
. "$MODDIR/common.sh"
yz_restore_properties
rm -f /data/adb/yinzero_x6886/boot_guard
rmdir /data/adb/yinzero_x6886/lock 2>/dev/null
rmdir /data/adb/yinzero_x6886 2>/dev/null
# The manager removes overlays; reboot lets Android init start firmware services.
