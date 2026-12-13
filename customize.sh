#!/system/bin/sh
SKIPUNZIP=1
[ -n "$MODPATH" ] && [ "$MODPATH" != / ] || abort "Invalid module path."
API_LEVEL=${API:-$(getprop ro.build.version.sdk)}
case "$API_LEVEL" in
  ''|*[!0-9]*) abort "Cannot detect Android API level." ;;
  *) [ "$API_LEVEL" -ge 21 ] || abort "Android API 21 or newer is required." ;;
esac
ABI=$(getprop ro.product.cpu.abi)
case "$ABI" in
  arm64-v8a) ARCH_DIR=arm64-v8a ;;
  armeabi-v7a|armeabi) ARCH_DIR=armeabi-v7a ;;
  x86_64) ARCH_DIR=x86_64 ;;
  x86) ARCH_DIR=x86 ;;
  *) abort "Unsupported ABI: $ABI" ;;
esac
ui_print "YinZero: detecting device and selecting $ARCH_DIR..."
unzip -o "$ZIPFILE" 'module.prop' 'system.prop' '*.sh' "bin/$ARCH_DIR/*" -d "$MODPATH" >/dev/null 2>&1 || abort "Package extraction failed."
mkdir -p "$MODPATH/bin" || abort "Cannot create binary directory."
mv -f "$MODPATH/bin/$ARCH_DIR/yinzerod" "$MODPATH/bin/yinzerod" || abort "Missing YinZero binary."
mv -f "$MODPATH/bin/$ARCH_DIR/yinzero-stub" "$MODPATH/bin/yinzero-stub" || abort "Missing stub binary."
rmdir "$MODPATH/bin/$ARCH_DIR"
set_perm_recursive "$MODPATH" 0 0 0755 0644
set_perm_recursive "$MODPATH/bin" 0 0 0755 0755
for script in "$MODPATH"/*.sh; do set_perm "$script" 0 0 0755; done
if REPORT=$("$MODPATH/bin/yinzerod" customize --moddir "$MODPATH" 2>&1); then
  RESULT=0
else
  RESULT=$?
fi
printf '%s\n' "$REPORT" | while IFS= read -r line; do ui_print "$line"; done
[ "$RESULT" -eq 0 ] || abort "YinZero preflight failed (exit $RESULT)."
if [ -d "$MODPATH/system" ]; then
  set_perm_recursive "$MODPATH/system" 0 0 0755 0755
fi
