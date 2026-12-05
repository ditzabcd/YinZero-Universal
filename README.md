# YinZero Universal

YinZero Universal is a native C11 Android root module (`yinzerod`) designed to reduce unnecessary kernel and userland debug logging and curb third-party background wakelocks without breaking Android crash diagnostics, security auditing, thermal management, or system stability.

Unlike legacy log-killer scripts that overwrite system binaries with empty files or forcibly kill `logd` and `tombstoned`, YinZero Universal probes device capabilities at runtime and applies scoped, reversible optimizations across Android versions, SoC vendors, and root environments.

---

## Core Capabilities & System Architecture

### 1. Runtime Hardware & Capability Detection (`src/detect/device_detect.c`)
At startup, `yinzerod` inspects the running environment instead of relying on hardcoded device or vendor assumptions:
- **OS & Kernel:** Reads Android SDK level, release string, `uname()` kernel `major.minor.patch`, and CPU ABI (`arm64-v8a`, `armeabi-v7a`, `x86_64`, `x86`).
- **SoC Classification:** Detects Qualcomm, MediaTek, Exynos, Unisoc, Google Tensor, HiSilicon Kirin, or Generic/AOSP platforms via `ro.board.platform`, `ro.hardware`, and `ro.soc.manufacturer`.
- **Root & Mount Environment:** Identifies Magisk, KernelSU, or APatch, resolves available `resetprop` binaries, and probes write/read permissions on `/proc` and `/sys` nodes before issuing any writes. Unavailable nodes are skipped cleanly.

### 2. Non-Destructive Logger Optimizer (`src/logger/logger_mgr.c`)
YinZero trims noisy debug output while explicitly protecting core diagnostic subsystems:
- **Kernel Console & Tracing:** Sets `/proc/sys/kernel/printk` console threshold to `4` (`KERN_WARNING`) with ratelimiting enabled, disables `ftrace` (`tracing_on=0`) when present, and turns off heavy ramdump parameters without removing kernel panic reporting.
- **Ring Buffer Tuning:** Caps `persist.logd.size.debug` and `persist.logd.size.verbose` to `64K` and disables verbose HAL/surfaceflinger/camera/BT snoop debug flags.
- **Vendor-Scoped Suppression:** Stops optional vendor diagnostic daemons (`mobile_log_d`, `emdlogger*`, `connsyslogger`, `diag_mdlog`, `cnss_diag`, `slogmodem`, `ylog`, `tcpdump`) only when their init definitions exist on the device.
- **Strict Protection List:** Never stops, kills, or disables `logd`, `logcatd`, `tombstoned`, `crash_dump32`, `crash_dump64`, `debuggerd`, `debuggerd64`, `incidentd`, `statsd`, `auditd`, or `thermal-engine`.

### 3. Protected Wakelock Optimizer (`src/wakelock/wakelock_opt.c`)
- **Kernel Wakeup Audit:** Scans `/sys/class/wakeup/wakeup*` to log non-critical wakeup sources exceeding `wakelock_threshold_ms` (default `60000` ms) while ignoring protected hardware domains (`alarm`, `rtc`, `timerfd`, `modem`, `ril`, `qmi`, `ccci`, `charger`, `battery`, `usb`, `thermal`, `tsens`, `PowerManager`, `suspend`, `gpio`, `key`).
- **Scoped User AppOps:** Reads `/data/system/packages.list` and applies `cmd appops set <pkg> WAKE_LOCK ignore` strictly to third-party packages (`UID >= 10000`). Core Android packages, dialer, messaging, clock/alarm apps, GMS, and root managers are excluded.
- **Clean Reversal:** Running `uninstall` restores `WAKE_LOCK allow` for tuned user packages.

### 4. Metamodule Compatibility & Bootloop Guard (`src/meta/metamodule.c`, `src/core/config.c`)
- **Mount Delegation:** Does not declare `metamodule=1` or execute conflicting manual `mount(2)` calls. Detects `/data/adb/metamodule` (KernelSU/APatch) or Magisk Magic Mount and manages `skip_mount` automatically when no `/system` overlay files are staged.
- **Atomic Config & Recovery:** Stores settings in `/data/adb/yinzero/yinzero.conf` via atomic temp-file rename with automatic fallback to `yinzero.conf.bak` if corruption or out-of-range values are detected.
- **Bootloop Guard:** Records `/proc/sys/kernel/random/boot_id` during `post-fs-data` and clears the marker once `service` completes after `sys.boot_completed=1`. If a reboot occurs before `service` finishes, the next `post-fs-data` pass creates `$MODDIR/disable` automatically.

---

## Repository Structure

```text
.
├── include/
│   └── yinzero.h                 # Shared types, status codes, capability flags, and APIs
├── src/
│   ├── main.c                    # CLI entry point (customize, post-fs-data, service, action, status, uninstall)
│   ├── core/
│   │   ├── config.c              # Strict parser, atomic writer, .bak recovery, and boot_id guard
│   │   └── log.c                 # Rotating logger (/data/adb/yinzero/yinzero.log) and path resolver
│   ├── detect/
│   │   └── device_detect.c       # SDK, kernel, ABI, SoC vendor, root manager, and sysfs probing
│   ├── meta/
│   │   └── metamodule.c          # KernelSU/APatch metamodule and Magisk mount delegation
│   ├── logger/
│   │   └── logger_mgr.c          # Protected service/property filter and kernel/userland log tuner
│   ├── wakelock/
│   │   └── wakelock_opt.c        # /sys/class/wakeup auditor and UID >= 10000 appops manager
│   ├── custom/
│   │   └── customizer.c          # Stale vendor log cleaner, AOSP font helper, and uninstaller
│   └── stub/
│       └── stub_main.c           # Valid ELF replacement stub binary (yinzero-stub)
├── tests/
│   └── test_yinzero.c            # Unit and mock Android rootfs lifecycle test suite
├── .github/workflows/
│   └── build.yml                 # Automated static analysis, NDK build, release, and Telegram notifier
├── Makefile                      # Host test, Clang static analyzer, and multi-ABI NDK build rules
├── module.prop                   # Module metadata
├── system.prop                   # Safe baseline read-only/debug property overrides
├── customize.sh                  # ABI selector and binary installer wrapper
├── post-fs-data.sh               # Early boot wrapper -> yinzerod post-fs-data
├── service.sh                    # Post-boot wrapper -> yinzerod service
├── action.sh                     # Manager Action button -> yinzerod action & status
└── uninstall.sh                  # Cleanup wrapper -> yinzerod uninstall
