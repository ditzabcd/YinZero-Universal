"""Host lifecycle and ELF contract checks; never operate on the host rootfs."""
import argparse
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BIN = ROOT / "build/host/yinzerod"
STUB = ROOT / "build/host/yinzero-stub"
SCRIPTS = ("post-fs-data.sh", "service.sh", "action.sh", "uninstall.sh")


def run(args, code=0, visible=False, **kwargs):
    result = subprocess.run([str(a) for a in args], capture_output=True, timeout=30, **kwargs)
    assert result.returncode == code, (args, result.returncode, result.stdout, result.stderr)
    interactive = len(args) > 1 and str(args[0]) == str(BIN) and args[1] in {"customize", "action", "status"}
    if interactive or visible:
        assert result.stdout, (args, "missing interactive report")
        assert result.stderr == b"", (args, result.stderr)
    else:
        assert result.stdout == result.stderr == b"", (args, result.stdout, result.stderr)
    return result


def write(path, value, executable=False):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(value)
    if executable:
        path.chmod(0o755)


def installer_report():
    with tempfile.TemporaryDirectory(prefix="yinzero-installer-") as temp:
        mod = Path(temp) / "module"
        mod.mkdir()
        harness = '''
ui_print() { printf '%s\\n' "$*"; }
abort() { ui_print "$*"; exit 1; }
getprop() { echo arm64-v8a; }
set_perm_recursive() { :; }
set_perm() { :; }
unzip() {
  mkdir -p "$MODPATH/bin/arm64-v8a"
  printf '#!/bin/sh\\necho "Brand: FixtureBrand"\\necho "Model: Fixture Phone"\\nexit %s\\n' "$NATIVE_RESULT" > "$MODPATH/bin/arm64-v8a/yinzerod"
  chmod 755 "$MODPATH/bin/arm64-v8a/yinzerod"
  touch "$MODPATH/bin/arm64-v8a/yinzero-stub"
}
. "$INSTALLER"
'''
        for native_result in (0, 3):
            env = dict(os.environ, MODPATH=str(mod), API="35", ZIPFILE="fixture.zip",
                       NATIVE_RESULT=str(native_result), INSTALLER=str(ROOT / "customize.sh"))
            result = subprocess.run(["sh", "-c", harness], env=env, capture_output=True)
            assert result.returncode == (0 if native_result == 0 else 1), result
            assert b"Brand: FixtureBrand" in result.stdout and b"Model: Fixture Phone" in result.stdout
            if native_result:
                assert b"preflight failed (exit 3)" in result.stdout


def lifecycle():
    installer_report()
    for args, code in (([], 2), (["version"], 0), (["invalid"], 2)):
        run([BIN, *args], code)
    invalid = subprocess.run([str(BIN), "action", "--bad"], capture_output=True)
    assert invalid.returncode == 2
    for arg in ("--version", "--help", "-v", "-h", "anything"):
        run([STUB, arg])
    with tempfile.TemporaryDirectory(prefix="yinzero-") as temp:
        root = Path(temp)
        mod = root / "data/adb/modules/yinzero"
        data = root / "data/adb/yinzero"
        mod.mkdir(parents=True)
        args = ["--sysroot", root, "--moddir", mod, "--datadir", data]
        run([BIN, "customize", *args], 3)
        assert not data.exists() and not (mod / "system").exists()
        # A module merely installed in modules/ must not be treated as selected.
        meta = root / "data/adb/modules/meta-test"
        write(meta / "module.prop", "id=meta-test\nmetamodule=1\n")
        run([BIN, "customize", *args], 3)
        selected = root / "data/adb/metamodule"
        write(selected / "module.prop", "id=meta-test\nmetamodule=1\n")
        run([BIN, "customize", *args], 3)  # A directory is not the manager's selected link.
        (selected / "module.prop").unlink()
        selected.rmdir()
        (root / "data/adb/metamodule").symlink_to(meta)
        write(meta / "disable", "")
        run([BIN, "customize", *args], 3)
        (meta / "disable").unlink()
        write(meta / "module.prop", "id=meta-test\nmetamodule=untrue\n")
        run([BIN, "customize", *args], 3)
        write(meta / "module.prop", "id=meta-test\nmetamodule=true\n")
        (root / "data/adb/ksu").mkdir()
        write(root / "system/build.prop", "ro.product.brand=TestBrand\nro.product.model=Test Phone\n"
              "ro.product.device=test-device\nro.soc.model=MT6789\nlog.tag=S\npersist.log.tag=S\n")
        write(root / "system/bin/atrace", "original", True)
        write(root / "system/bin/logd", "original daemon", True)
        write(mod / "bin/yinzero-stub", "invalid ELF", True)
        write(root / "vendor/bin/simpleperf", "original simpleperf", True)
        report = run([BIN, "customize", *args]).stdout.decode()
        assert "Brand: TestBrand" in report and "Model: Test Phone" in report
        assert "MediaTek / MT6789" in report and "Auto-selected ABI:" in report
        assert (mod / "skip_mount").exists()
        shutil.copy2(STUB, mod / "bin/yinzero-stub")
        run([BIN, "customize", *args])
        assert not (mod / "skip_mount").exists()
        assert not (mod / "system/bin/logd").exists()
        assert not (mod / "system/bin/atrace").exists()
        assert (root / "system/bin/atrace").read_text() == "original"
        simpleperf = mod / "system/vendor/bin/simpleperf"
        run([simpleperf, "--help"])
        # Stale payload replaced atomically; a destination symlink never writes outside.
        outside = root / "outside"
        outside.write_text("untouched")
        simpleperf.unlink()
        simpleperf.symlink_to(outside)
        run([BIN, "customize", *args])
        assert outside.read_text() == "untouched"
        assert not simpleperf.is_symlink()
        config = data / "yinzero.conf"
        assert config.stat().st_mode & 0o777 == 0o600
        defaults = config.read_text()
        assert "preserve_crash_logs=1\n" in defaults
        assert "printk_level=5\n" in defaults
        assert "disable_ftrace=0\n" in defaults
        assert "disable_ramdumps=0\n" in defaults
        assert "wakelock_opt=0\n" in defaults
        assert "clean_stale_logs=0\n" in defaults
        assert "disable_logd=1\n" in defaults
        before = config.stat().st_mtime_ns
        write(data / "yinzero.log", "legacy")
        write(data / "yinzero.log.old", "legacy")
        write(root / "proc/sys/kernel/random/boot_id", "boot-1\n")
        write(root / "proc/sys/kernel/printk", "7 4 1 7\n")
        run([BIN, "post-fs-data", *args])
        assert (data / ".boot_guard").exists()
        assert config.stat().st_mtime_ns == before
        assert not list(data.glob("*.log*"))
        # Even a legacy aggressive config must preserve diagnostics and wake sources.
        write(data / "system/dropbox/entry", "dropbox diagnostic")
        write(data / "tombstones/tombstone_01", "native crash")
        write(data / "vendor/ramdump/dump", "ramdump")
        write(data / "mtklog/old.log", "stale logger output")
        write(data / "system/packages.list", "com.example.app 10001 0 /data/user/0/com.example.app\n")
        config.write_text(defaults.replace("aggressive_mode=0", "aggressive_mode=1")
                          .replace("preserve_crash_logs=1", "preserve_crash_logs=0")
                          .replace("disable_ramdumps=0", "disable_ramdumps=1")
                          .replace("disable_ftrace=0", "disable_ftrace=1")
                          .replace("wakelock_opt=0", "wakelock_opt=1")
                          .replace("clean_stale_logs=0", "clean_stale_logs=1"))
        write(root / "sys/module/subsystem_restart/parameters/enable_ramdumps", "1\n")
        write(root / "sys/module/ramoops/parameters/dump_oops", "1\n")
        write(root / "sys/kernel/tracing/tracing_on", "1\n")
        wakeup = root / "sys/class/wakeup/wakeup0"
        write(wakeup / "name", "example-device\n")
        write(wakeup / "total_time_ms", "999999\n")
        write(wakeup / "device/power/wakeup", "enabled\n")
        marker = root / "side-effect"
        write(root / "system/bin/cmd", f"#!/bin/sh\n: > '{marker}'\n", True)
        write(root / "system/bin/appops", f"#!/bin/sh\n: > '{marker}'\n", True)
        write(root / "system/bin/stop", f"#!/bin/sh\n: > '{marker}'\n", True)
        run([BIN, "service", *args])
        assert not marker.exists()  # No service stops or blanket AppOps changes.
        assert (data / "system/dropbox/entry").read_text() == "dropbox diagnostic"
        assert (data / "tombstones/tombstone_01").read_text() == "native crash"
        assert (data / "vendor/ramdump/dump").read_text() == "ramdump"
        assert (data / "mtklog/old.log").read_text() == "stale logger output"
        assert (root / "sys/module/subsystem_restart/parameters/enable_ramdumps").read_text() == "1\n"
        assert (root / "sys/module/ramoops/parameters/dump_oops").read_text() == "1\n"
        assert (root / "sys/kernel/tracing/tracing_on").read_text() == "1\n"
        assert (wakeup / "device/power/wakeup").read_text() == "enabled\n"
        report = run([BIN, "action", *args]).stdout.decode()
        assert "Kernel controls verified: 1" in report
        assert "Silent tag properties verified: 2" in report
        assert "Action complete" in report
        assert not marker.exists()  # The explicit wake-lock option still has no side effects.
        assert (wakeup / "device/power/wakeup").read_text() == "enabled\n"
        # An isolated --sysroot must never contact a real property/service manager.
        write(root / "system/build.prop", "init.svc.logd=running\n")
        assert not (data / ".boot_guard").exists()  # Late-start service disarms after a normal pass.
        run([BIN, "service", *args])
        assert not (data / ".boot_guard").exists()
        run([BIN, "post-fs-data", *args])
        write(root / "proc/sys/kernel/random/boot_id", "boot-2\n")
        run([BIN, "post-fs-data", *args])
        assert (mod / "disable").exists()
        write(root / "proc/sys/kernel/printk", "7 4 1 7\n")
        report = run([BIN, "action", *args]).stdout.decode()
        assert "Module disabled; no changes applied" in report
        assert (root / "proc/sys/kernel/printk").read_text() == "7 4 1 7\n"
        (mod / "disable").unlink()
        # Boot hooks stay quiet; Action exposes the native report and exit status.
        for script in SCRIPTS:
            shutil.copy2(ROOT / script, mod / script)
        write(mod / "bin/yinzerod", "#!/bin/sh\necho noise\necho error >&2\nexit 7\n", True)
        for script in SCRIPTS:
            if script == "action.sh":
                result = subprocess.run(["sh", str(mod / script)], capture_output=True)
                assert result.returncode == 7 and result.stdout == b"noise\n"
                assert result.stderr == b"error\n"
            else:
                run(["sh", mod / script], 7)
        run([BIN, "uninstall", *args])
        assert not data.exists()
        assert (root / "system/bin/logd").read_text() == "original daemon"
        assert simpleperf.exists()  # Manager owns overlay removal.
    print("PASS: interactive reports, quiet boot hooks, mount preflight, ELF, boot guard, removal")


def elf_contract(directory):
    machines = {"arm64-v8a": (2, 183), "armeabi-v7a": (1, 40), "x86_64": (2, 62), "x86": (1, 3)}
    for abi, (elf_class, machine) in machines.items():
        for name in ("yinzerod", "yinzero-stub"):
            path = Path(directory) / abi / name
            data = path.read_bytes()
            assert data[:4] == b"\x7fELF" and data[4] == elf_class
            assert struct.unpack_from("<HH", data, 16) == (3, machine)  # PIE ET_DYN
            symbols = subprocess.check_output(["readelf", "--dyn-syms", "-W", path], text=True)
            for line in symbols.splitlines():
                symbol = line.split()[-1].split("@")[0] if line.split() else ""
                # Stdio is allowed for explicit installer/Action reports. Runtime
                # silence is checked above; Android logging stays unlinked.
                assert symbol not in {"vprintf", "perror", "syslog", "vsyslog",
                                      "vsnprintf", "strftime", "localtime_r", "__android_log_print",
                                      "__android_log_write", "__android_log_assert"}, (path, line)
            dynamic = subprocess.check_output(["readelf", "-d", path], text=True)
            assert "liblog.so" not in dynamic and "libc++" not in dynamic
            headers = subprocess.check_output(["readelf", "-lW", path], text=True)
            for line in headers.splitlines():
                if line.strip().startswith("LOAD"):
                    assert int(line.split()[-1], 16) >= 16384, (path, line)
            print(f"PASS: {path} ({len(data)} bytes)")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--elf")
    options = parser.parse_args()
    if options.elf:
        elf_contract(options.elf)
    else:
        lifecycle()
