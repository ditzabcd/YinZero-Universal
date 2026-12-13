"""Exercise the X6886 shell module with fake properties and init files."""
import os
from pathlib import Path
import re
import shlex
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "variants/x6886"
SHELL = shlex.split(os.environ.get("TEST_SHELL", "sh"))


class X6886Tests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="yinzero-x6886-")
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.mod = self.root / "module"
        self.mod.mkdir()
        self.props = self.root / "properties"
        self.props.mkdir()
        self.putprop("ro.product.model", "Infinix X6886")
        self.putprop("ro.product.device", "Infinix-X6886")
        self.putprop("ro.product.brand", "Infinix")
        self.putprop("ro.product.cpu.abi", "arm64-v8a")
        self.putprop("ro.build.version.sdk", "35")
        self.putprop("ro.os_version", "XOS V15.0.0")
        self.putprop("ro.soc.model", "MT6789")
        meta = self.root / "data/adb/modules/any-name"
        meta.mkdir(parents=True)
        (meta / "module.prop").write_text("id=any-name\nmetamodule=true\n")
        (self.root / "data/adb/metamodule").symlink_to(meta)
        self.meta = meta

        content = (SOURCE / "common.sh").read_text()
        prefixes = ("/data/adb", "/system/etc", "/system_ext/etc", "/vendor/etc",
                    "/odm/etc", "/product/etc", "/apex/", "/proc/")
        content = re.sub("|".join(re.escape(p) for p in prefixes),
                         lambda m: str(self.root) + m[0], content)
        live_logcat = str(self.root / "system/bin/logcat")
        content = content.replace(
            "if [ -f /system/bin/logcat ] && [ -x /system/bin/logcat ] && [ ! -L /system/bin/logcat ]; then",
            f"if [ -f {live_logcat} ] && [ -x {live_logcat} ] && [ ! -L {live_logcat} ]; then")
        (self.mod / "common.sh").write_text(content)
        (self.mod / "stubs").mkdir()
        (self.mod / "stubs/logcat").write_bytes((SOURCE / "stubs/logcat").read_bytes())
        self.harness = r'''
getprop() {
  if [ "$#" -eq 0 ]; then
    for p in "$PROPS"/*; do printf '[%s]: [%s]\n' "${p##*/}" "$(cat "$p")"; done
  else cat "$PROPS/$1" 2>/dev/null; fi
}
setprop() {
  printf '%s=%s\n' "$1" "$2" >> "$CALLS"
  [ "${DENY:-}" != "$1" ] || return 1
  if [ "$1" = ctl.stop ]; then printf stopped > "$PROPS/init.svc.$2"
  else printf '%s' "$2" > "$PROPS/$1"; fi
}
kill() {
  printf 'kill %s\n' "$*" >> "$CALLS"
  rm -f "$PROC_ROOT/$2/exe"
  rmdir "$PROC_ROOT/$2" 2>/dev/null
}
. "$MODDIR/common.sh"
'''

    def putprop(self, key, value):
        path = self.props / key
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(value)

    def write_init(self, path, content):
        target = self.root / path
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(content)
        return target

    def run_shell(self, command, code=0, **extra):
        env = dict(os.environ)
        env.update(MODDIR=str(self.mod), PROPS=str(self.props),
                   CALLS=str(self.root / "calls"), PROC_ROOT=str(self.root / "proc"))
        env.update(extra)
        result = subprocess.run([*SHELL, "-c", self.harness + command], env=env,
                                capture_output=True, text=True, timeout=15)
        self.assertEqual(result.returncode, code, result.stdout + result.stderr)
        return result.stdout

    def firmware_init(self):
        self.write_init("system/etc/init/logd.rc", "service logd /system/bin/logd\n")
        self.write_init("system_ext/etc/init/mobile_log_d.rc",
                        "service mobile_log_d /system_ext/bin/mobile_log_d\n"
                        "service bsplogstart /system_ext/bin/mobile_log_d --ftrace bsp\n"
                        "service mobile_log_d_contorl /system_ext/bin/mobile_log_d --control copy\n")

    def test_exact_device_rom_and_metamodule_gate(self):
        self.run_shell("yz_preflight")
        self.putprop("ro.product.model", "X6886B")
        self.putprop("ro.product.device", "X6886B")
        self.run_shell("yz_preflight", 1)
        self.putprop("ro.product.model", "Infinix X6886")
        self.putprop("ro.os_version", "XOS V14.0.0")
        self.run_shell("yz_preflight", 1)
        self.putprop("ro.os_version", "XOS V15.0.0")
        self.putprop("ro.build.version.sdk", "34")
        self.run_shell("yz_preflight", 1)
        self.putprop("ro.build.version.sdk", "35")
        (self.meta / "disable").touch()
        self.run_shell("yz_preflight", 1)
        (self.meta / "disable").unlink()
        self.run_shell("yz_preflight")
        self.assertFalse((self.root / "calls").exists())

    def test_inventory_uses_only_exact_firmware_service_commands(self):
        self.firmware_init()
        self.write_init("vendor/etc/init/logger.rc",
                        "service vendor.tranlogconfig /vendor/bin/tranlogconfig\n"
                        "service unknown.logger /vendor/bin/camera_logger\n"
                        "service tranlog /vendor/bin/tranlog\n    critical\n")
        self.write_init("system_ext/etc/init/vendor-logging.rc",
                        "service connsyslogger /system_ext/bin/connsyslogger\n"
                        "service emdlogger /system/system_ext/bin/emdlogger\n"
                        "service mdlogger /system/system_ext/bin/mdlogger\n"
                        "service aee_callback /system_ext/bin/aee -C\n")
        self.run_shell("yz_inventory")
        self.assertEqual((self.mod / "targets.services").read_text().splitlines(), sorted([
            "aee_callback|/system_ext/bin/aee -C",
            "bsplogstart|/system_ext/bin/mobile_log_d --ftrace bsp",
            "connsyslogger|/system_ext/bin/connsyslogger",
            "emdlogger|/system/system_ext/bin/emdlogger",
            "logd|/system/bin/logd",
            "mdlogger|/system/system_ext/bin/mdlogger",
            "mobile_log_d|/system_ext/bin/mobile_log_d",
            "mobile_log_d_contorl|/system_ext/bin/mobile_log_d --control copy",
            "vendor.tranlogconfig|/vendor/bin/tranlogconfig",
        ]))

    def test_inventory_fails_when_expected_firmware_services_are_missing(self):
        self.write_init("system/etc/init/logd.rc", "service logd /system/bin/logd\n")
        output = self.run_shell("yz_inventory || echo \"$YZ_ERROR\"")
        self.assertIn("mobile_log_d", output)

    def test_init_stop_and_kill_are_limited_to_exact_firmware_executables(self):
        self.firmware_init()
        self.run_shell("yz_inventory")
        (self.mod / "targets.services").write_text(
            "logd|/system/bin/logd\nmobile_log_d|/system_ext/bin/mobile_log_d\n"
            "forged|/vendor/bin/mobile_log_d\n")
        proc = self.root / "proc"
        for pid, target in (("101", "/system/bin/logd"),
                            ("102", "/system/bin/logd-helper"),
                            ("103", "/system_ext/bin/mobile_log_d"),
                            ("104", "/system_ext/bin/mobile_log_d-helper")):
            entry = proc / pid
            entry.mkdir(parents=True)
            (entry / "exe").symlink_to(target)
        self.putprop("init.svc.logd", "running")
        self.putprop("init.svc.mobile_log_d", "running")
        self.putprop("init.svc.forged", "running")
        output = self.run_shell("YZ_STOP_REQUEST=0 YZ_STOP_SKIP=0 YZ_STOPPED=0 YZ_RUNNING=0\n"
                                "yz_stop_services\necho \"$YZ_STOP_REQUEST/$YZ_STOPPED/$YZ_RUNNING\"",
                                DENY="ctl.stop")
        self.assertIn("0/0/2", output)
        self.assertEqual((self.props / "init.svc.forged").read_text(), "running")
        calls = (self.root / "calls").read_text()
        self.assertIn("kill -9 101", calls)
        self.assertIn("kill -9 103", calls)
        self.assertNotIn("kill -9 102", calls)
        self.assertNotIn("kill -9 104", calls)
        output = self.run_shell("yz_stop_services\n"
                                "echo \"$YZ_STOP_REQUEST/$YZ_STOPPED/$YZ_RUNNING\"\n"
                                "echo \"Exact target processes remaining after one check=$YZ_PROCESS_REMAINING\"")
        self.assertIn("2/2/0", output)
        self.assertIn("Exact target processes remaining after one check=0", output)

    def test_action_checks_orphaned_targets_even_when_init_reports_stopped(self):
        (self.mod / "targets.services").write_text("logd|/system/bin/logd\n")
        self.putprop("init.svc.logd", "stopped")
        entry = self.root / "proc/105"
        entry.mkdir(parents=True)
        (entry / "exe").symlink_to("/system/bin/logd")
        output = self.run_shell("yz_apply")
        self.assertIn("kill -9 105", (self.root / "calls").read_text())
        self.assertNotIn("ctl.stop=", (self.root / "calls").read_text())
        self.assertIn("Exact target processes remaining after one check=0", output)

    def test_action_reports_failure_when_target_survives_and_then_exits(self):
        (self.mod / "targets.services").write_text("logd|/system/bin/logd\n")
        self.putprop("init.svc.logd", "running")
        entry = self.root / "proc/106"
        entry.mkdir(parents=True)
        (entry / "exe").symlink_to("/system/bin/logd")
        output = self.run_shell(
            'kill() { printf "kill %s\\n" "$*" >> "$CALLS"; return 1; }\nyz_apply', 1)
        self.assertIn("Exact target processes remaining after one check=1", output)
        self.assertIn("remain after the one-shot stop pass", output)
        self.assertEqual((self.root / "calls").read_text().count("kill -9 106"), 1)

    def test_vendor_properties_are_snapshotted_applied_and_conditionally_restored(self):
        keys = ("persist.vendor.em.dy.debug", "vendor.MB.prdebug",
                "vendor.MB.ftrace.log", "persist.vendor.uartconsole.enable")
        values = ("0", "1", "bsp", "1")
        for key, value in zip(keys, values):
            self.putprop(key, value)
        self.run_shell("yz_backup_properties")
        snapshot = (self.mod / "original.properties").read_text().splitlines()
        self.assertEqual(snapshot, [f"{key}={value}" for key, value in zip(keys, values)])

        (self.root / "proc").mkdir()
        (self.root / "proc/mtprintk").write_text("3\n")
        (self.root / "proc/dynamic_debug/control").parent.mkdir(parents=True)
        (self.root / "proc/dynamic_debug/control").write_text("")
        (self.mod / "targets.services").write_text("")
        output = self.run_shell("YZ_PROP_OK=0 YZ_PROP_SKIP=0\nyz_apply",
                                CALLS=str(self.root / "property-calls"))
        self.assertIn("Firmware properties accepted=4", output)
        self.assertEqual((self.props / keys[0]).read_text(), "1")
        self.assertEqual((self.props / keys[1]).read_text(), "0")
        self.assertEqual((self.props / keys[2]).read_text(), "off")
        self.assertEqual((self.props / keys[3]).read_text(), "0")
        self.assertEqual((self.root / "proc/mtprintk").read_text(), "0\n")
        self.assertIn("file *mediatek* -p", (self.root / "proc/dynamic_debug/control").read_text())

        self.putprop(keys[1], "user-change")
        self.run_shell("yz_restore_properties")
        for key, original in zip(keys, values):
            expected = "user-change" if key == keys[1] else original
            self.assertEqual((self.props / key).read_text(), expected)

    def test_upgrade_restores_older_draft_global_properties(self):
        (self.mod / "original.properties").write_text(
            "log.tag=D\nlogd.kernel=true\npersist.vendor.em.dy.debug=0\n")
        self.putprop("log.tag", "S")
        self.putprop("logd.kernel", "false")
        self.putprop("persist.vendor.em.dy.debug", "0")
        self.run_shell("yz_backup_properties")
        self.assertEqual((self.props / "log.tag").read_text(), "D")
        self.assertEqual((self.props / "logd.kernel").read_text(), "true")
        self.assertIn("vendor.MB.prdebug=", (self.mod / "original.properties").read_text())

    def test_logcat_stub_is_the_only_overlay(self):
        live = self.root / "system/bin/logcat"
        live.parent.mkdir(parents=True)
        live.write_text("firmware executable")
        live.chmod(0o755)
        self.run_shell("yz_stage_stub")
        stub = self.mod / "system/bin/logcat"
        self.assertTrue(stub.is_file())
        result = subprocess.run([*SHELL, str(stub), "-b", "all"], capture_output=True, timeout=5)
        self.assertEqual((result.returncode, result.stdout, result.stderr), (0, b"", b""))
        self.assertEqual([p.relative_to(self.mod / "system").as_posix()
                          for p in (self.mod / "system").rglob("*") if p.is_file()], ["bin/logcat"])

    def test_missing_logcat_removes_stale_overlay_and_skips_mount(self):
        stale = self.mod / "system/bin/logcat"
        stale.parent.mkdir(parents=True)
        stale.write_text("old stub")
        self.run_shell("yz_stage_stub")
        self.assertFalse(stale.exists())
        self.assertTrue((self.mod / "skip_mount").exists())

    def test_wrong_device_has_no_runtime_side_effect(self):
        self.putprop("ro.product.model", "Other")
        self.putprop("ro.product.device", "Other")
        self.run_shell("yz_run", 1)
        self.assertFalse((self.root / "calls").exists())

    def test_only_manual_action_runs_the_runtime_pass(self):
        self.assertTrue((SOURCE / "action.sh").is_file())
        for hook in ("service.sh", "post-fs-data.sh", "post-mount.sh", "boot-completed.sh", "system.prop"):
            self.assertFalse((SOURCE / hook).exists(), hook)
        self.assertEqual((SOURCE / "action.sh").read_text().splitlines()[-1], "yz_run")

    def test_installer_prepares_only_firmware_targets_and_shell_stub(self):
        self.firmware_init()
        (self.mod / "service.sh").write_text("old boot hook")
        (self.mod / "post-fs-data.sh").write_text("old early hook")
        live = self.root / "system/bin/logcat"
        live.parent.mkdir(parents=True)
        live.write_text("firmware executable")
        live.chmod(0o755)
        installer = (SOURCE / "customize.sh").read_text().replace(
            "/data/adb/", str(self.root) + "/data/adb/")
        setup = '''
MODPATH=$MODDIR
BOOTMODE=true
ZIPFILE=fixture.zip
ui_print() { printf '%s\\n' "$*"; }
abort() { printf '%s\\n' "$*"; exit 1; }
unzip() { :; }
set_perm_recursive() { :; }
set_perm() { :; }
'''
        output = self.run_shell(setup + installer)
        self.assertIn("X6886 Extreme", output)
        self.assertIn("Prepared. Reboot", output)
        self.assertTrue((self.mod / "original.properties").exists())
        self.assertIn("mobile_log_d|/system_ext/bin/mobile_log_d",
                      (self.mod / "targets.services").read_text())
        self.assertTrue((self.mod / "system/bin/logcat").is_file())
        self.assertFalse((self.mod / "service.sh").exists())
        self.assertFalse((self.mod / "post-fs-data.sh").exists())
        self.assertFalse((self.root / "calls").exists())

    def test_all_payload_files_are_text_and_shell_parses(self):
        for path in SOURCE.rglob("*"):
            if not path.is_file():
                continue
            self.assertNotEqual(path.suffix, ".c")
            path.read_text(encoding="utf-8")
            self.assertFalse(path.read_bytes().startswith(b"\x7fELF"))
            if path.suffix == ".sh" or path.name in {"update-binary", "logcat"}:
                subprocess.run([*SHELL, "-n", str(path)], check=True)


if __name__ == "__main__":
    unittest.main()
