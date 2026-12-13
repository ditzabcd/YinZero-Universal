#!/system/bin/sh
# shellcheck disable=SC2034
# One-shot controls for services and properties confirmed in the X6886 firmware.

yz_prop() { getprop "$1" 2>/dev/null; }
yz_say() { printf '%s\n' "$*"; }

yz_device_check() {
  YZ_ERROR=
  YZ_MODEL=$(yz_prop ro.product.model)
  YZ_DEVICE=$(yz_prop ro.product.device)
  YZ_BRAND=$(yz_prop ro.product.brand)
  YZ_SOC=$(yz_prop ro.soc.model)
  [ -n "$YZ_SOC" ] || YZ_SOC=$(yz_prop ro.board.platform)
  YZ_SDK=$(yz_prop ro.build.version.sdk)
  YZ_XOS=
  for yz_key in ro.os_version ro.xos.version ro.tran.os.version ro.vendor.tran.os.version ro.build.version.xos; do
    yz_value=$(yz_prop "$yz_key")
    case "$yz_value" in
      15|15.*|XOS15|XOS15.*|XOS\ 15|XOS\ 15.*|XOS\ V15|XOS\ V15.*|XOS_V15|XOS_V15.*)
        YZ_XOS=$yz_value
        break
        ;;
    esac
  done

  yz_match=0
  for yz_key in ro.product.model ro.product.device ro.product.vendor.model ro.product.vendor.device; do
    yz_value=$(yz_prop "$yz_key")
    case "$yz_value" in
      X6886|Infinix\ X6886|Infinix-X6886) yz_match=1 ;;
    esac
  done
  [ "$yz_match" = 1 ] || { YZ_ERROR='Only Infinix X6886 is supported.'; return 1; }
  [ "$YZ_SDK" = 35 ] && [ -n "$YZ_XOS" ] || {
    YZ_ERROR='Requires Android 15 (API 35) and an explicit XOS 15 version property.'
    return 1
  }
  [ "$(yz_prop ro.product.cpu.abi)" = arm64-v8a ] || {
    YZ_ERROR='Requires the X6886 arm64-v8a userspace.'
    return 1
  }
}

yz_meta_check() {
  YZ_META=/data/adb/metamodule
  [ -L "$YZ_META" ] && [ -d "$YZ_META" ] &&
    [ ! -e "$YZ_META/disable" ] && [ ! -e "$YZ_META/remove" ] || {
      YZ_ERROR='An enabled, selected /data/adb/metamodule symlink is required.'
      return 1
    }
  case "$(sed -n 's/^metamodule=//p' "$YZ_META/module.prop" 2>/dev/null)" in
    1|true) ;;
    *) YZ_ERROR='Selected module does not declare metamodule=1/true.'; return 1 ;;
  esac
  YZ_META_ID=$(sed -n 's/^id=//p' "$YZ_META/module.prop" 2>/dev/null | head -n 1)
  [ -n "$YZ_META_ID" ] || { YZ_ERROR='Selected metamodule has no module ID.'; return 1; }
}

yz_preflight() { yz_device_check && yz_meta_check; }

yz_conflict_check() {
  for yz_other in /data/adb/modules/yinzero /data/adb/modules_update/yinzero; do
    if [ -f "$yz_other/module.prop" ] && [ ! -e "$yz_other/disable" ] && [ ! -e "$yz_other/remove" ]; then
      YZ_ERROR='Disable/remove YinZero Universal before using X6886 Extreme.'
      return 1
    fi
  done
}

yz_report_device() {
  yz_say "YinZero X6886 Extreme | ${YZ_BRAND:-unknown} | ${YZ_MODEL:-unknown} | ${YZ_DEVICE:-unknown}"
  yz_say "SoC: ${YZ_SOC:-not reported} | XOS: ${YZ_XOS:-not reported} | API: ${YZ_SDK:-unknown}"
  yz_say "Metamodule: ${YZ_META_ID:-unavailable} (mount implementation delegated)"
}

# Exact service declarations observed in the public X6886-15.1.1.103SP09 dump.
# Crash/exception handlers are included because this variant disables diagnostics.
yz_firmware_target() {
  case "$1|$2" in
    'logd|/system/bin/logd'|\
    'connsyslogger|/system_ext/bin/connsyslogger'|\
    'emdlogger|/system/system_ext/bin/emdlogger'|\
    'emdlogger1|/system/system_ext/bin/emdlogger1'|\
    'mdlogger|/system/system_ext/bin/mdlogger'|\
    'mobile_log_d|/system_ext/bin/mobile_log_d'|\
    'bsplogstart|/system_ext/bin/mobile_log_d --ftrace bsp'|\
    'cplogstart|/system_ext/bin/mobile_log_d --ftrace connsyspicus'|\
    'trace_buf_off|/system_ext/bin/mobile_log_d --ftrace off'|\
    'mobile_log_d_contorl|/system_ext/bin/mobile_log_d --control copy'|\
    'mobile_log_d_sublog_config|/system_ext/bin/mobile_log_d --control sublog_config'|\
    'netdiag|/system_ext/bin/netdiag'|\
    'loghidlsysservice|/system_ext/bin/loghidlsysservice'|\
    'loghidlvendorservice|/vendor/bin/loghidlvendorservice'|\
    'tranlog|/vendor/bin/tranlog'|\
    'vendor.tranlogconfig|/vendor/bin/tranlogconfig'|\
    'aee_aed|/system_ext/bin/aee_aed'|\
    'aee-reinit|/system_ext/bin/aee_aed --reinit'|\
    'anrdump|/system_ext/bin/aee -q'|\
    'aee_set_md_ver_prop|/system_ext/bin/aee -P'|\
    'aee_callback|/system_ext/bin/aee -C'|\
    'aeedump|/system_ext/bin/aee -g 1'|\
    'aee_aed64|/system_ext/bin/aee_aed64'|\
    'aee_aed64_v2|/system_ext/bin/aee_aed64_v2'|\
    'aee-reinit_v2|/system_ext/bin/aee_aed64_v2 --reinit'|\
    'anrdump_v2|/system_ext/bin/aee_v2 -q'|\
    'aee_set_md_ver_prop_v2|/system_ext/bin/aee_v2 -P'|\
    'aee_callback_v2|/system_ext/bin/aee_v2 -C'|\
    'aeedump_v2|/system_ext/bin/aee_v2 -g 1'|\
    'aee.log-1-1|/vendor/bin/hw/vendor.mediatek.hardware.aee@1.1-service'|\
    'aee_aedv64_v2|/vendor/bin/aee_aedv64_v2'|\
    'aeev_set_last_shutdown_v2|/vendor/bin/aeev_v2 -S')
      return 0
      ;;
    *) return 1 ;;
  esac
}

# Read init declarations as data; never source or execute an init file.
yz_inventory() {
  : > "$MODDIR/targets.services" || return 1
  for yz_dir in /system/etc/init /system_ext/etc/init /vendor/etc/init /odm/etc/init /product/etc/init /apex/*/etc/init; do
    for yz_rc in "$yz_dir"/*.rc "$yz_dir"/hw/*.rc; do
      [ -f "$yz_rc" ] || continue
      awk '
        function flush() {
          if (name != "") print name "|" command "|" protected
          name=""; command=""; protected=0
        }
        /^[^ \t#]/ { flush() }
        $1 == "service" && NF >= 3 {
          name=$2; command=$3
          for (i=4; i<=NF; i++) command=command " " $i
        }
        $1 == "critical" || $1 == "reboot_on_failure" { protected=1 }
        END { flush() }
      ' "$yz_rc"
    done
  done | while IFS='|' read -r yz_name yz_command yz_protected; do
    case "$yz_protected" in 1) continue ;; esac
    yz_firmware_target "$yz_name" "$yz_command" || continue
    printf '%s|%s\n' "$yz_name" "$yz_command"
  done | sort -u > "$MODDIR/targets.services"

  grep -Fqx 'logd|/system/bin/logd' "$MODDIR/targets.services" &&
    grep -Fqx 'mobile_log_d|/system_ext/bin/mobile_log_d' "$MODDIR/targets.services" || {
      YZ_ERROR='Expected X6886 logd/mobile_log_d init declarations were not found.'
      return 1
    }
}

yz_stage_stub() {
  YZ_STUBS=0
  yz_dest=$MODDIR/system/bin/logcat
  if [ -f /system/bin/logcat ] && [ -x /system/bin/logcat ] && [ ! -L /system/bin/logcat ]; then
    mkdir -p "${yz_dest%/*}" || return 1
    cp "$MODDIR/stubs/logcat" "$yz_dest" || return 1
    chmod 0755 "$yz_dest" || return 1
    YZ_STUBS=1
    rm -f "$MODDIR/skip_mount"
  else
    rm -f "$yz_dest"
    : > "$MODDIR/skip_mount"
  fi
}

yz_dependencies() {
  for yz_cmd in getprop setprop sed head readlink; do
    command -v "$yz_cmd" >/dev/null 2>&1 || {
      YZ_ERROR="Missing Android utility: $yz_cmd"
      return 1
    }
  done
}

yz_install_dependencies() {
  yz_dependencies || return 1
  for yz_cmd in awk sort grep cp chmod mkdir rm rmdir wc; do
    command -v "$yz_cmd" >/dev/null 2>&1 || {
      YZ_ERROR="Missing Android utility: $yz_cmd"
      return 1
    }
  done
}

yz_backup_properties() {
  if [ -f "$MODDIR/original.properties" ]; then
    # Remove values managed by the previous X6886 draft before replacing its
    # broader system.prop. Restore only values that still equal that draft.
    while IFS='=' read -r yz_key yz_value; do
      case "$yz_key" in
        log.tag|persist.log.tag|log.tag.*|persist.log.tag.*) yz_old_expected=S ;;
        logd.kernel|logd.auditd|logd.auditd.dmesg|logd.auditd.events) yz_old_expected=false ;;
        persist.logd.logpersistd|logd.logpersistd) yz_old_expected=stop ;;
        *) continue ;;
      esac
      [ "$(yz_prop "$yz_key")" = "$yz_old_expected" ] || continue
      setprop "$yz_key" "$yz_value" 2>/dev/null
    done < "$MODDIR/original.properties"
  else
    : > "$MODDIR/original.properties" || return 1
  fi
  for yz_key in persist.vendor.em.dy.debug vendor.MB.prdebug vendor.MB.ftrace.log persist.vendor.uartconsole.enable; do
    if ! awk -F= -v key="$yz_key" '$1 == key { found=1 } END { exit !found }' "$MODDIR/original.properties"; then
      printf '%s=%s\n' "$yz_key" "$(yz_prop "$yz_key")" >> "$MODDIR/original.properties" || return 1
    fi
  done
  chmod 0600 "$MODDIR/original.properties"
}

yz_setprop() {
  if setprop "$1" "$2" 2>/dev/null && [ "$(yz_prop "$1")" = "$2" ]; then
    YZ_PROP_OK=$((YZ_PROP_OK + 1))
  else
    YZ_PROP_SKIP=$((YZ_PROP_SKIP + 1))
  fi
}

yz_restore_properties() {
  [ -f "$MODDIR/original.properties" ] || return 0
  while IFS='=' read -r yz_key yz_value; do
    case "$yz_key" in
      persist.vendor.em.dy.debug) yz_expected=1 ;;
      vendor.MB.prdebug) yz_expected=0 ;;
      vendor.MB.ftrace.log) yz_expected=off ;;
      persist.vendor.uartconsole.enable) yz_expected=0 ;;
      *) continue ;;
    esac
    [ "$(yz_prop "$yz_key")" = "$yz_expected" ] || continue
    setprop "$yz_key" "$yz_value" 2>/dev/null
  done < "$MODDIR/original.properties"
}

yz_kernel_controls() {
  YZ_NODE_REQUEST=0 YZ_NODE_SKIP=0 YZ_DEBUG_REQUEST=0
  if [ -w /proc/mtprintk ] && (printf '0\n' > /proc/mtprintk) 2>/dev/null; then
    YZ_NODE_REQUEST=$((YZ_NODE_REQUEST + 1))
  else
    YZ_NODE_SKIP=$((YZ_NODE_SKIP + 1))
  fi
  if [ -w /proc/dynamic_debug/control ] &&
      (printf 'file *mediatek* -p\n' > /proc/dynamic_debug/control) 2>/dev/null; then
    YZ_DEBUG_REQUEST=1
  fi
}

yz_match_firmware_executable() {
  YZ_EXE_MATCH=0
  while IFS= read -r yz_target; do
    [ -n "$yz_target" ] && [ "$YZ_EXE" = "$yz_target" ] && {
      YZ_EXE_MATCH=1
      break
    }
  done <<EOF
$YZ_STOP_EXES
EOF
  [ "$YZ_EXE_MATCH" = 1 ]
}

yz_stop_services() {
  YZ_STOP_REQUEST=0 YZ_STOP_SKIP=0 YZ_STOPPED=0 YZ_RUNNING=0 YZ_KILL=0
  YZ_STOP_EXES= YZ_PROCESS_REMAINING=0
  while IFS='|' read -r yz_name yz_command; do
    [ -n "$yz_name" ] || continue
    yz_firmware_target "$yz_name" "$yz_command" || continue
    YZ_STOP_EXES="${YZ_STOP_EXES}${yz_command%% *}
"
    case "$(yz_prop "init.svc.$yz_name")" in
      starting|running|restarting|stopping)
        if setprop ctl.stop "$yz_name" 2>/dev/null; then
          YZ_STOP_REQUEST=$((YZ_STOP_REQUEST + 1))
        else
          YZ_STOP_SKIP=$((YZ_STOP_SKIP + 1))
        fi
        ;;
    esac
  done < "$MODDIR/targets.services"

  # One exact-path pass for every firmware target; never kill by name or substring.
  if [ -n "$YZ_STOP_EXES" ]; then
    for yz_proc in /proc/[0-9]*; do
      [ -d "$yz_proc" ] || continue
      YZ_EXE=$(readlink "$yz_proc/exe" 2>/dev/null) || continue
      yz_match_firmware_executable || continue
      [ "$(readlink "$yz_proc/exe" 2>/dev/null)" = "$YZ_EXE" ] || continue
      if kill -9 "${yz_proc##*/}" 2>/dev/null; then YZ_KILL=$((YZ_KILL + 1)); fi
    done

    # Final one-shot verification only; no waiting or repeated checks.
    for yz_proc in /proc/[0-9]*; do
      [ -d "$yz_proc" ] || continue
      YZ_EXE=$(readlink "$yz_proc/exe" 2>/dev/null) || continue
      yz_match_firmware_executable && YZ_PROCESS_REMAINING=$((YZ_PROCESS_REMAINING + 1))
    done
  fi

  while IFS='|' read -r yz_name yz_command; do
    [ -n "$yz_name" ] || continue
    yz_firmware_target "$yz_name" "$yz_command" || continue
    case "$(yz_prop "init.svc.$yz_name")" in
      stopped) YZ_STOPPED=$((YZ_STOPPED + 1)) ;;
      starting|running|restarting|stopping) YZ_RUNNING=$((YZ_RUNNING + 1)) ;;
    esac
  done < "$MODDIR/targets.services"
}

yz_apply() {
  YZ_PROP_OK=0 YZ_PROP_SKIP=0
  yz_setprop persist.vendor.em.dy.debug 1
  yz_setprop vendor.MB.prdebug 0
  yz_setprop vendor.MB.ftrace.log off
  yz_setprop persist.vendor.uartconsole.enable 0
  yz_kernel_controls
  yz_stop_services
  yz_say "Firmware properties accepted=$YZ_PROP_OK skipped=$YZ_PROP_SKIP"
  yz_say "MTK controls requested=$YZ_NODE_REQUEST skipped=$YZ_NODE_SKIP; dynamic-debug requests=$YZ_DEBUG_REQUEST"
  yz_say "Init stop requests=$YZ_STOP_REQUEST rejected=$YZ_STOP_SKIP; exact-executable kill signals=$YZ_KILL"
  yz_say "Exact target processes remaining after one check=$YZ_PROCESS_REMAINING"
  yz_say "Services observed stopped=$YZ_STOPPED still-running=$YZ_RUNNING"
  yz_say 'No daemon, watcher, background job, or audit/thermal/power control.'
  [ "$YZ_PROCESS_REMAINING" = 0 ] && [ "$YZ_RUNNING" = 0 ] || {
    YZ_ERROR='Some exact logger processes or init services remain after the one-shot stop pass.'
    yz_say "$YZ_ERROR"
    return 1
  }
}

yz_run() {
  yz_preflight && yz_conflict_check && yz_dependencies || { yz_say "$YZ_ERROR"; return 1; }
  [ ! -e "$MODDIR/disable" ] && [ ! -e "$MODDIR/remove" ] || {
    yz_say 'Module disabled or pending removal; nothing applied.'
    return 0
  }
  [ -r "$MODDIR/targets.services" ] && [ -r "$MODDIR/original.properties" ] || {
    yz_say 'Installation inventory/property snapshot missing. Reinstall the module.'
    return 1
  }
  yz_report_device
  yz_apply
}
