#!/system/bin/sh
SKIPUNZIP=1

ui_print "*****************************************"
ui_print "*     YINZERO UNIVERSAL AGGRESSIVE      *"
ui_print "*  Full Native ELF Stub & Log/WL Kill   *"
ui_print "*****************************************"

# Pre-flight metamodule check for KernelSU & APatch environments
if [ -n "$KSU" ] || [ -d "/data/adb/ksu" ] || [ -n "$APATCH" ] || [ -d "/data/adb/ap" ]; then
  META_FOUND=0
  if [ -s "/data/adb/metamodule/module.prop" ] && [ ! -e "/data/adb/metamodule/disable" ] && [ ! -e "/data/adb/metamodule/remove" ]; then
    META_FOUND=1
  else
    for mprop in /data/adb/modules/*/module.prop; do
      [ -s "$mprop" ] || continue
      mdir="${mprop%/module.prop}"
      [ -e "$mdir/disable" ] && continue
      [ -e "$mdir/remove" ] && continue
      if grep -Eq '^metamodule=(1|true)$' "$mprop" 2>/dev/null; then
        META_FOUND=1
        break
      fi
    done
  fi

  if [ "$META_FOUND" -eq 0 ]; then
    abort "! [YinZero] Metamodule kosong atau tidak terpasang! Pasang metamodule terlebih dahulu."
  fi
fi

unzip -o "$ZIPFILE" '*' -x 'META-INF/*' -d "$MODPATH" >&2

ABI=$(getprop ro.product.cpu.abi)
case "$ABI" in
  arm64*|aarch64*) ARCH_DIR="arm64-v8a" ;;
  armeabi*|arm*)   ARCH_DIR="armeabi-v7a" ;;
  x86_64*)         ARCH_DIR="x86_64" ;;
  x86*)            ARCH_DIR="x86" ;;
  *)               ARCH_DIR="arm64-v8a" ;;
esac

if [ ! -f "$MODPATH/bin/$ARCH_DIR/yinzerod" ] || [ ! -f "$MODPATH/bin/$ARCH_DIR/yinzero-stub" ]; then
  abort "! [YinZero] Unsupported device ABI: $ABI"
fi

mkdir -p "$MODPATH/system/bin"
cp -f "$MODPATH/bin/$ARCH_DIR/yinzerod" "$MODPATH/system/bin/yinzerod"
cp -f "$MODPATH/bin/$ARCH_DIR/yinzero-stub" "$MODPATH/bin/yinzero-stub"

set_perm_recursive "$MODPATH" 0 0 0755 0644
set_perm_recursive "$MODPATH/bin" 0 0 0755 0755
set_perm "$MODPATH/system/bin/yinzerod" 0 0 0755

if ! "$MODPATH/system/bin/yinzerod" customize --moddir "$MODPATH"; then
  abort "! [YinZero] Metamodule atau metode mount tidak valid. Instalasi dibatalkan."
fi

set_perm_recursive "$MODPATH/system" 0 0 0755 0755
ui_print "- Aggressive ELF stubbing complete. Reboot to activate."
