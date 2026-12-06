# YinZero Universal

Native C11 Android root module (`yinzerod`) that replaces system and vendor logging/tracing daemons with valid ELF stubs, silences kernel/userland debug output, and restricts background wakelocks.

Instead of replacing binaries with `0-byte` dummy files (which trigger `Exec format error` in Android `init`), YinZero dynamically copies a compiled C11 ELF stub (`yinzero-stub`) over existing logging targets in the module overlay while keeping core Android runtime and SoC hardware bring-up binaries intact.

---

## How It Works

### 1. Dynamic ELF Stubbing (`src/logger/logger_mgr.c`)
During installation (`customize`) and early boot (`post-fs-data`), `yinzerod` scans `/system/bin`, `/vendor/bin`, `/system_ext/bin`, `/product/bin`, and `/odm/bin` against a 124-entry target list and stages `yinzero-stub` (an ELF executable that exits `0` immediately) into `$MODDIR/system/...`:
- **Android Logging & Crash Daemons:** `logd`, `logcat`, `logcatd`, `logwrapper`, `tombstoned`, `crash_dump32`, `crash_dump64`, `debuggerd`, `debuggerd64`, `incidentd`, `statsd`, `auditd`, `dumpsys`, `dumpstate`, `bugreport`, `bugreportz`.
- **Tracing & Profiling:** `atrace`, `perfetto`, `traced`, `traced_probes`, `traced_perf`, `simpleperf`, `heapprofd`, `profcollectd`, `iprofd`, `klogd`, `syslogd`, `dmesg`.
- **Vendor Diagnostics:** MediaTek (`mobile_log_d`, `emdlogger1..5`, `connsyslogger`, `mtklog`, `aee_aed*`, `stp_dump3`, `atcid`), Qualcomm (`diag_mdlog*`, `cnss_diag`, `tcpdump`, `pktlogconf`, `subsystem_ramdump`, `ssr_diag`), Unisoc (`slogmodem`, `ylog*`, `apr`), Samsung (`exynos_logd`), Xiaomi (`mqsasd`, `mcd`, `misysdiagnose`), Transsion (`tran_log`, `tlogd`), and Huawei (`hiview`, `hwlogd`, `dubaid`).
- **Protected Runtime & SoC Binaries:** Never overwrites `sh`, `toybox`, `toolbox`, `linker*`, `init`, `app_process*`, `servicemanager`, `zygote*`, `vold`, `stop`, `cmd`, `appops`, `dex2oat*`, `dexdump`, `oatdump`, or SoC bring-up daemons (`wmt_loader`, `wmt_launcher`, `ccci_mdinit`, `ccci_fsd`, `mtkrild`, `gsm0710muxd`, `thermal_manager`, `thermalloadalgod`, `autokd`).

### 2. Kernel, Property & Process Silencer (`src/logger/logger_mgr.c`, `system.prop`)
- **Kernel & Sysfs:** Sets `/proc/sys/kernel/printk` to `0 0 0 0`, disables `printk_devkmsg`, turns off `ftrace` (`tracing_on=0`), disables subsystem `ramdumps`/`ramoops`, and silences binder, GPU (`kgsl`), and MediaTek (`mtk_printk_ctrl`, `ccci`) debug nodes when present.
- **Properties:** Applies `logd.disable=1`, `ro.logd.size=0`, `tombstoned.max_tombstone_count=0`, `ro.audit.log=0`, `persist.traced.enable=0`, and vendor log flags via `resetprop`.
- **Daemon Termination:** Calls `/system/bin/stop` on logging services and scans `/proc/[pid]/comm` to send `SIGKILL` to surviving logger processes without shell `killall` dependencies.

### 3. Wakelock & Background Restriction (`src/wakelock/wakelock_opt.c`)
- **Kernel Wakeup Sources:** Writes `disabled` to `/sys/class/wakeup/wakeup*/device/power/wakeup` while excluding physical wake keys and alarms (`power_button`, `gpio-keys`, `qpnp_pon`, `mtk-kpd`, `alarm`, `rtc`).
- **AppOps Restriction:** Reads `/data/system/packages.list` and sets `WAKE_LOCK` and `RUN_IN_BACKGROUND` to `ignore` via `cmd appops` (excluding `android`, `com.android.systemui`, `com.android.settings`, phone/telephony, clock/alarm, and root managers). Restores `allow` on `uninstall`.

### 4. Metamodule Auto-Detection & Bootloop Guard (`src/meta/metamodule.c`, `src/core/config.c`)
- **Metamodule Check:** Detects active mount backends across KernelSU, APatch, and Magisk (`OverlayFS`, `Magic Mount`, `VFS / SUSFS`, `Bind Mount`). Automatically aborts installation if KernelSU or APatch is running without an active metamodule.
- **Config Recovery:** Stores settings in `/data/adb/yinzero/yinzero.conf` using atomic temp-file renames with automatic fallback to `yinzero.conf.bak`.
- **Bootloop Guard:** Writes `/proc/sys/kernel/random/boot_id` to `/data/adb/yinzero/.boot_guard` during `post-fs-data` and removes it once `service` completes after boot. If a reboot happens before `service` finishes, the next boot creates `$MODDIR/disable` automatically.

---

## Layout

```text
├── include/yinzero.h              # Shared structs, capability flags, prototypes
├── src/
│   ├── main.c                     # CLI entry point & unbuffered status/action output
│   ├── core/config.c              # Atomic config parser/writer, .bak recovery, boot_id guard
│   ├── core/log.c                 # Rotating logger (/data/adb/yinzero/yinzero.log)
│   ├── detect/device_detect.c     # SDK, kernel, ABI, SoC, root manager & sysfs probing
│   ├── meta/metamodule.c          # Metamodule backend detection & preflight validation
│   ├── logger/logger_mgr.c        # 124-target ELF stubber, sysfs/prop silencer, /proc killer
│   ├── wakelock/wakelock_opt.c    # /sys/class/wakeup & appops WAKE_LOCK/RUN_IN_BACKGROUND
│   ├── custom/customizer.c        # Stale vendor log cleaner, font sync, uninstaller
│   └── stub/stub_main.c           # Minimal C11 ELF stub (exits 0)
├── tests/test_yinzero.c           # Host unit & mock rootfs lifecycle tests
├── Makefile                       # Host tests, Clang static analyzer, NDK multi-ABI build
├── module.prop                    # Module metadata
├── system.prop                    # Baseline property overrides
├── customize.sh                   # Metamodule preflight check, ABI selector, ELF stub trigger
├── post-fs-data.sh                # Early boot stage -> yinzerod post-fs-data
├── service.sh                     # Post-boot stage -> yinzerod service
├── action.sh                      # Manager Action button -> yinzerod action & status
└── uninstall.sh                   # AppOps restore & cleanup -> yinzerod uninstall