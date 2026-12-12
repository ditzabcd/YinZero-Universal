#!/system/bin/sh
SKIPUNZIP=1
# customize.sh is sourced: redirect only this block, preserving manager descriptors.
{
  [ -n "$MODPATH" ] && [ "$MODPATH" != / ] || abort ""
  case "${API:-$(getprop ro.build.version.sdk)}" in
    ''|*[!0-9]*) abort "" ;;
    *) [ "${API:-$(getprop ro.build.version.sdk)}" -ge 21 ] || abort "" ;;
  esac
  ABI=$(getprop ro.product.cpu.abi)
  case "$ABI" in
    arm64-v8a) ARCH_DIR=arm64-v8a ;;
    armeabi-v7a|armeabi) ARCH_DIR=armeabi-v7a ;;
    x86_64) ARCH_DIR=x86_64 ;;
    x86) ARCH_DIR=x86 ;;
    *) abort "" ;;
  esac
  unzip -o "$ZIPFILE" 'module.prop' 'system.prop' '*.sh' "bin/$ARCH_DIR/*" -d "$MODPATH" || abort ""
  mkdir -p "$MODPATH/bin" || abort ""
  mv -f "$MODPATH/bin/$ARCH_DIR/yinzerod" "$MODPATH/bin/yinzerod" || abort ""
  mv -f "$MODPATH/bin/$ARCH_DIR/yinzero-stub" "$MODPATH/bin/yinzero-stub" || abort ""
  rmdir "$MODPATH/bin/$ARCH_DIR" || abort ""
  set_perm_recursive "$MODPATH" 0 0 0755 0644
  set_perm_recursive "$MODPATH/bin" 0 0 0755 0755
  for script in "$MODPATH"/*.sh; do set_perm "$script" 0 0 0755; done
  "$MODPATH/bin/yinzerod" customize --moddir "$MODPATH" || abort ""
  if [ -d "$MODPATH/system" ]; then
    set_perm_recursive "$MODPATH/system" 0 0 0755 0755
  fi
} >/dev/null 2>&1
