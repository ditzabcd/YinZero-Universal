# YinZero Universal

YinZero is a small, native-C Android root **module** for suppressing a limited,
documented set of kernel and Android logging controls. Module installation and
system-file mounting are deliberately separate: KernelSU/APatch use their
already-selected metamodule, and Magisk uses its built-in module mount. YinZero
does **not** implement a mount daemon or replace the root manager.

## Architecture

- `customize.sh` selects the device's existing ABI, installs only the matching
  binaries, checks mount availability, and stages supported targets before the
  root manager's mount phase.
- KernelSU/APatch mounting is delegated to the manager-selected
  `/data/adb/metamodule` module. That module must be enabled, declare
  `metamodule=1` or `metamodule=true`, and be selected through the manager's
  active metamodule link. YinZero does not infer that a module is selected from
  its name, a filesystem type, or unrelated installed module metadata.
- The `system/` tree follows the normal root-manager module layout. Magisk uses
  its built-in Magic Mount; KernelSU/APatch use their one active metamodule.
  `skip_mount` is set when the tree contains no real replacement files.
- Native hooks are **one-shot**: an early post-fs-data pass, one late-start
  service pass, and the optional manager Action. Each executable exits when
  finished. There is no YinZero daemon, service, timer, polling loop, or
  application/JNI shared-library injection.
- `/data/adb/yinzero/yinzero.conf` holds optional configuration. It is created
  only after module, root-manager, and mount preflight succeeds; writes use
  private permissions and same-directory atomic replacement. Missing or
  unsupported facilities are skipped without logging or blocking boot.

## Logging controls

- Compiled-in YinZero logging calls, debug macros, and Android `__android_log_*`
  interfaces have silent compatibility macros in `include/zero_log.h`; log
  arguments are not evaluated. Fatal Android assertions retain abort behavior
  without formatting their message. The binaries do not link `liblog`.
- The old rotating YinZero log is removed. On a normal run the native program
  and its shell hooks redirect standard input, output, and error to `/dev/null`.
  The installer also suppresses YinZero-owned UI output; failure is indicated
  by the root manager's installer result. Existing legacy YinZero log files
  are removed on the next successful native invocation.
- Kernel controls are attempted only through the existing writable `printk`,
  trace, and crash-dump sysfs/proc interfaces. Missing nodes and denied writes
  are ignored. `system.prop` sets a small static subset of standard Android
  properties once through the root manager instead of spawning a process for
  every property. Android/vendor builds may ignore, restrict, or reset these
  properties.
- `service.sh` issues quiet, one-shot `stop` requests for selected logger
  services that init reports as running. Unavailable commands and properties
  are skipped. YinZero does not signal processes by scanning PIDs, override
  system-service restart policy, replace `logd`, or install invalid, empty, or
  fake ELF files as core daemons. ELF stubs are limited to selected optional
  command-line profiling/report tools that exist as regular executable files.

### Scope and limitations

"Zero log" is not a guarantee that an Android device or third-party code emits
no logs. Kernel messages, audit/security events, SELinux denials, crash reports,
root-manager output, vendor-specific sinks, remote services, and application
logs may be inaccessible, required for device operation, or outside this
module's control. YinZero does not inject into other processes, patch arbitrary
vendor libraries, hook undocumented logger symbols, or claim to disable every
vendor debug flag. Device-, kernel-, property-, and SELinux-specific behavior
must be validated on the target device. Some Android/vendor logging services
are essential; stopping or stubbing them can impair a device and is deliberately
not the default strategy.

The optional legacy `wakelock_opt=1` setting can alter kernel wakeup controls
and third-party AppOps. It is **off by default**. AppOps `default` restoration
does not recover a package's previous custom AppOps value. Do not enable this
option unless you accept that limitation. Existing kernel controls and other
modules' mount contents are not restored by YinZero's uninstaller; removing
the module removes its overlay through the root manager.

## Compatibility

- Module/install lifecycle: Magisk modules, and KernelSU/APatch deployments
  where a valid active metamodule is installed. Modern KernelSU/APatch require
  that metamodule to mount system-file overlays. APatch installation is through
  its manager; its documented installer is not a custom-recovery installer.
- Binary ABIs: `arm64-v8a`, `armeabi-v7a`, `x86_64`, and `x86`. The installer
  explicitly rejects other ABIs; this is **not** a RISC-V or arbitrary-ABI
  binary. Four targets do not guarantee every kernel, vendor, mount backend,
  device, or OEM logging implementation is tested or supported.
- Minimum native target: Android API 21 (Android 5.0) for the four provided
  builds. Actual installation and individual operations also depend on the
  installed root manager, permissions, SELinux policy, kernel configuration,
  and available interfaces. No single compatibility claim can guarantee all
  Android releases, chipsets, or OEM modifications.
- Hardware detection is informational and has a generic fallback; operation
  checks the relevant interface rather than requiring a known chipset. KernelSU
  and APatch module operations require the selected mount manager even when the
  hardware itself is otherwise supported.

## Installation, operation, and removal

1. Install and reboot into Magisk, or install and activate exactly one suitable
   metamodule for KernelSU/APatch, reboot as instructed, and verify that the
   root manager recognizes it.
2. Install the YinZero ZIP **in the root manager**, not a generic custom
   recovery. The installer selects the matching ABI, verifies the native
   preflight, and fails closed if mounting is unavailable. Restore any existing
   module backups before enabling invasive settings.
3. Reboot. The one-shot early hook applies available kernel controls; the
   one-shot late-start hook requests selected service stops. Use the root
   manager's Action button only for an intentional manual pass. No status,
   progress, debug, or diagnostic text is printed by the module.
4. To remove, disable/remove YinZero in the manager and reboot so its overlay
   and boot scripts are removed. The uninstall hook cleans only YinZero's
   private configuration directory. Keep the KernelSU/APatch metamodule: it is
   shared infrastructure for **other** modules.

The boot-loop guard sets the module's own `disable` marker after an interrupted
previous boot and disarms on the normal late-start pass. If a device fails to
boot, use the root manager's rescue/disable mechanism from recovery or safe
mode. Early-hook failures are silent by design.

## Build and verification

Run the host checks locally with a C11 compiler, Python 3, and Clang (or GCC's
`-fanalyzer` fallback):

```sh
make test
make static-check
```

Android cross-compilation, ELF verification, and ZIP packaging run in the
`.github/workflows/build.yml` GitHub Actions workflow using NDK r27d. The
verified ZIP and checksum are uploaded as a temporary workflow artifact; this
workflow does not push commits, tags, or releases. Push and manual runs send
short Telegram status notifications when the `TELEGRAM_BOT_TOKEN` secret is
configured; no Telegram credential is stored in the repository.

The native executables contain no `liblog` dependency, target 16 KiB-aligned
ELF load segments, and are checked by `tests/test_lifecycle.py`. Host tests use
an isolated temporary root and a compiled ELF stub. Static test output is for
the developer's build only; it is not printed by the installed module.

## Layout

```text
include/yinzero.h             shared interfaces and configuration
include/zero_log.h            compile-time silent logger compatibility macros
src/core/compat.c             silent stdio, safe one-shot execution, path helper
src/core/config.c             atomic private config and early-hook boot guard
src/detect/device_detect.c    weak Android property API and file/interface fallback
src/meta/metamodule.c         active-metamodule preflight and standard overlay staging
src/logger/logger_mgr.c       ELF-checked optional stubs and available kernel controls
src/main.c                    silent, one-shot native hook dispatcher
src/stub/stub_main.c          silent successful optional-command ELF stub
src/wakelock/wakelock_opt.c   explicit opt-in wakeup/AppOps compatibility controls
src/custom/customizer.c       existing opt-in file cleanup and module-private removal
customize.sh                  quiet ABI-selecting root-manager installation
post-fs-data.sh               single early boot hook
service.sh                    single late-start hook
action.sh                     silent on-demand manager hook
uninstall.sh                  quiet module-data cleanup
tests/                        host behavior, shell, and Android ELF checks
```
