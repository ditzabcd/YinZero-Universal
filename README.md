# YinZero Universal

The independent shell-only **X6886 / XOS 15 Extreme** variant lives in
[`variants/x6886`](variants/x6886/README.md). It has its own module ID and ZIP;
it requires an active metamodule and must not be enabled alongside Universal.
Logger checks and stops run only from manual Action, with no boot hooks or resident process.

YinZero is a small, native-C Android root **module** that reduces selected
Android/kernel logging. By default it requests silent Android tags and stops
`logd` through Android init; this reduces Android diagnostic and crash-log
collection. Existing crash files, tracing, security audit controls, thermal/power
behavior, and wake locks are left untouched. Module installation
and system-file mounting are deliberately separate: KernelSU/APatch use their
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
- `/data/adb/yinzero/yinzero.conf` holds compatibility and optional settings. It is created
  only after module, root-manager, and mount preflight succeeds; writes use
  private permissions and same-directory atomic replacement. Missing or
  unsupported facilities are skipped without blocking boot. Installer and Action
  reports show detected brand, model, chipset, ABI, root manager and controls.

## Logging controls

- Compiled-in YinZero logging calls, debug macros, and Android `__android_log_*`
  interfaces have silent compatibility macros in `include/zero_log.h`; log
  arguments are not evaluated. Fatal Android assertions retain abort behavior
  without formatting their message. The binaries do not link `liblog`.
- The old rotating YinZero log is removed. Boot hooks redirect standard input,
  output, and error to `/dev/null`. Installer and Action explicitly print a report.
  Existing legacy YinZero log files
  are removed on the next successful native invocation.
- Kernel console verbosity is lowered no further than warning priority; userspace
  writes into the kernel message buffer may be disabled where the standard
  interface permits it. Binder diagnostics and vendor-specific controls remain
  untouched; missing nodes and denied writes are ignored.
- `system.prop` requests silent (`S`) priority for Android tag-based logging.
  Android/vendor builds may ignore, restrict, or reset this property. Kernel,
  audit, crash, incident, and tracing controls are left alone. The late-start and
  Action passes reapply and read back tag properties, then request `ctl.stop=logd`
  when `disable_logd=1` (default). Action reports the accepted request separately
  from the current service state because init processes it asynchronously.
  Per-tag overrides and direct/vendor logging can bypass global tag settings.
- The optional ELF overlay is limited to existing regular `simpleperf`
  executables. Android tracing (`atrace`), `bugreport`, `dmesg`, crash tools, log
  daemons, and multicall symlinks are never stubbed. No vendor-specific logging,
  GPU, thermal, or power control is guessed or changed.

### Scope and limitations

"Zero log" is not a guarantee that an Android device or third-party code emits
no logs. Kernel messages, audit/security events, SELinux denials, crash reports,
root-manager output, vendor-specific sinks, remote services, and application
logs may be inaccessible, required for device operation, or outside this
module's control. YinZero does not inject into other processes, patch arbitrary
vendor libraries, hook undocumented logger symbols, or claim to disable every
vendor debug flag. Device-, kernel-, property-, and SELinux-specific behavior
must be validated on the target device. Some Android/vendor logging services
are essential; stopping `logd` can affect diagnostics or ROM functionality.
Set `disable_logd=0` to keep it running, then reboot. No daemon executable is stubbed.
This setting lives in `/data/adb/yinzero/yinzero.conf`. Older configurations
without this key use the new default (`1`); add `disable_logd=0` to opt out.
Stopping a service is a single request, with no restart-blocking loop. A later
ROM service trigger may start `logd` again. Disabling the module and rebooting
allows Android to start its services normally; existing `persist.log.tag=S`
can survive removal and can be reset manually with `setprop persist.log.tag W`.

Existing crash data is preserved: the module never clears tombstones, DropBox,
ramdumps, or kernel trace data, never disables ramdump controls or tracing, and
does not directly stop Android crash/incident services. Stopping `logd` can still
reduce the logs available to them. Legacy `preserve_crash_logs`,
`disable_ramdumps`, `disable_ftrace`, `clean_stale_logs`, and `wakelock_opt`
configuration keys are accepted for compatibility but cannot override these
safety choices. Wakeup-source controls and package AppOps are never changed.
The old recursive stale-log cleanup behavior is disabled, including when an old
config enables it. Removing the module removes its overlay through the root
manager; YinZero does not attempt to restore unrelated system controls.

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
- Hardware detection reads standard Android build properties (including SoC
  model/manufacturer fallbacks), kernel release, architecture, root-manager
  state, and the interfaces used for capability checks. Matching is
  informational and has a generic fallback; operation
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
3. Reboot. The one-shot early hook applies available safe logging controls; the
   one-shot late-start hook reapplies silent tag properties and requests stopping
   `logd` unless disabled in the configuration. Use
   the root manager's Action button only for an intentional manual pass. No
   background debug logging is produced. Installer and Action show concise reports,
   including skipped/unverified controls; unknown device fields are labeled unknown.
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
build workflow only validates and packages; it does not create tags or
releases.

After a successful `YinZero Build` on `main`, `.github/workflows/release.yml`
automatically derives a major/minor/patch SemVer bump from conventional commit
history (`BREAKING CHANGE`/`!` = major, `feat` = minor, otherwise patch), updates
`module.prop`, native version constants, and `CHANGELOG.md`, rebuilds the package,
commits the metadata, creates a tag, and publishes the GitHub Release marked
`latest` with GitHub-generated history-based notes. It also supports manual
dispatch for recovery. If a tag exists without a release, the workflow retries
that release without creating a duplicate version. Enable Actions write access
in repository settings so the release workflow's `GITHUB_TOKEN` can push the
version commit/tag and publish the release.

`.github/workflows/notify.yml` is separate from build and release. It reports
Build and Release start/completion status to Telegram when the
`TELEGRAM_BOT_TOKEN` secret is configured; no Telegram credential is stored in
the repository.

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
src/wakelock/wakelock_opt.c   safe legacy wakelock API; no wakeup/AppOps writes
src/custom/customizer.c       diagnostic-preserving cleanup and private-data removal
customize.sh                  quiet ABI-selecting root-manager installation
post-fs-data.sh               single early boot hook
service.sh                    single late-start hook
action.sh                     silent on-demand manager hook
uninstall.sh                  quiet module-data cleanup
tests/                        host behavior, shell, and Android ELF checks
.github/scripts/release_version.py   history-based SemVer metadata updater
.github/workflows/release.yml        separate release pipeline
.github/workflows/notify.yml         separate Build/Release notifications
CHANGELOG.md                         generated release history
```
