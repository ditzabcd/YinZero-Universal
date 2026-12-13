#include "yinzero.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* In-process property service double: never contact the host/Android services. */
int __system_property_get(const char *key, char *value);
int __system_property_set(const char *key, const char *value);
static int stop_requests;
static bool deny_stop;
static const char *logd_state = "running";
int __system_property_get(const char *key, char *value) {
    const char *result = strcmp(key, "init.svc.logd") == 0 ? logd_state : "S";
    strcpy(value, result);
    return (int)strlen(result);
}
int __system_property_set(const char *key, const char *value) {
    assert(strcmp(key, "ctl.stop") == 0 && strcmp(value, "logd") == 0);
    if (deny_stop) return -1;
    stop_requests++;
    return 0;
}

static void test_logd_control(void) {
    yz_device_info_t dev = {0};
    yz_config_t cfg;
    yz_config_set_defaults(&cfg);
    yz_apply_stats_t stats = {0};
    yz_logger_apply_late(&dev, &cfg, &stats);
    assert(stop_requests == 1 && stats.logd_stop_requested == 1);
    deny_stop = true;
    yz_logger_apply_late(&dev, &cfg, &stats);
    assert(stop_requests == 1 && stats.logd_stop_requested == 1);
    deny_stop = false;
    logd_state = "stopped";
    yz_logger_apply_late(&dev, &cfg, &stats);
    assert(stop_requests == 1);
    logd_state = "running";
    cfg.disable_logd = 0;
    yz_logger_apply_late(&dev, &cfg, &stats);
    assert(stop_requests == 1);
    cfg.disable_logd = 1;
    strcpy(dev.sys_root, "/isolated-fixture");
    yz_logger_apply_late(&dev, &cfg, &stats);
    assert(stop_requests == 1);
    printf("[PASS] test_logd_control\n");
}

static void mkdir_p(const char *path) {
    char tmp[YZ_MAX_PATH + 128];
    (void)snprintf(tmp, sizeof(tmp), "%s", path);
    for (char *p = tmp + 1; *p != '\0'; p++) {
        if (*p == '/') {
            *p = '\0';
            (void)mkdir(tmp, 0755);
            *p = '/';
        }
    }
    (void)mkdir(tmp, 0755);
}

static void write_text(const char *path, const char *content) {
    FILE *fp = fopen(path, "w");
    assert(fp != NULL);
    fputs(content, fp);
    fclose(fp);
}

static void make_temp_template(char *out, size_t cap, const char *prefix) {
    const char *dir = getenv("TMPDIR");
    if (dir == NULL || dir[0] == '\0') dir = "/tmp";
    size_t len = strlen(dir);
    int n = snprintf(out, cap, "%s%s%sXXXXXX", dir,
                     dir[len - 1] == '/' ? "" : "/", prefix);
    assert(n > 0 && (size_t)n < cap);
}

static void test_config_validation_and_recovery(void) {
    char tmp_dir[YZ_MAX_PATH];
    make_temp_template(tmp_dir, sizeof(tmp_dir), "yz_cfg_");
    assert(mkdtemp(tmp_dir) != NULL);

    char conf[YZ_MAX_PATH + 32];
    char bak[YZ_MAX_PATH + 32];
    (void)snprintf(conf, sizeof(conf), "%s/yinzero.conf", tmp_dir);
    (void)snprintf(bak, sizeof(bak), "%s/yinzero.conf.bak", tmp_dir);

    yz_config_t cfg;
    yz_config_set_defaults(&cfg);
    assert(cfg.aggressive_mode == 0);
    assert(cfg.stub_binaries == 1);
    assert(cfg.preserve_crash_logs == 1);
    assert(cfg.printk_level == 5);
    assert(cfg.disable_ftrace == 0);
    assert(cfg.disable_ramdumps == 0);
    assert(cfg.wakelock_opt == 0);
    assert(cfg.clean_stale_logs == 0);
    assert(yz_config_validate(&cfg) == YZ_OK);
    cfg.printk_level = 4;
    assert(yz_config_validate(&cfg) == YZ_OK); /* Legacy config remains readable. */
    cfg.printk_level = 5;
    assert(yz_config_save_atomic(conf, &cfg) == YZ_OK);
    assert(yz_config_save_atomic(bak, &cfg) == YZ_OK);

    write_text(conf, "printk_level=4294967297\n");

    yz_config_t recovered;
    assert(yz_config_load_with_recovery(conf, bak, &recovered) == YZ_OK);
    assert(recovered.printk_level == 5); /* out-of-int-range value rejected, backup used */

    write_text(conf, "printk_level=999\ncorrupted_entry\n");

    assert(yz_config_load_with_recovery(conf, bak, &recovered) == YZ_OK);
    assert(recovered.aggressive_mode == 0);
    assert(recovered.stub_binaries == 1);

    (void)unlink(conf);
    (void)unlink(bak);
    (void)rmdir(tmp_dir);
    printf("[PASS] test_config_validation_and_recovery\n");
}

static void test_capability_based_device_detection(void) {
    char root[YZ_MAX_PATH];
    make_temp_template(root, sizeof(root), "yz_detect_");
    assert(mkdtemp(root) != NULL);

    char path[YZ_MAX_PATH + 128];
    (void)snprintf(path, sizeof(path), "%s/system", root);
    mkdir_p(path);
    (void)snprintf(path, sizeof(path), "%s/proc/sys/kernel", root);
    mkdir_p(path);
    (void)snprintf(path, sizeof(path), "%s/sys/kernel/tracing", root);
    mkdir_p(path);
    (void)snprintf(path, sizeof(path), "%s/sys/class", root);
    mkdir_p(path);
    (void)snprintf(path, sizeof(path), "%s/system/build.prop", root);
    write_text(path, "ro.build.version.sdk=35\nro.build.version.release=15\n"
                     "ro.board.platform=unknown-board\nro.soc.model=SM8550\n"
                     "ro.product.manufacturer=Example\nro.product.brand=ExampleBrand\n"
                     "ro.product.model=Example Phone\nro.product.device=example\n");
    (void)snprintf(path, sizeof(path), "%s/proc/sys/kernel/printk", root);
    write_text(path, "7 4 1 7\n");
    (void)snprintf(path, sizeof(path), "%s/sys/kernel/tracing/tracing_on", root);
    write_text(path, "1\n");
    (void)snprintf(path, sizeof(path), "%s/sys/class/wakeup", root);
    mkdir_p(path);

    yz_device_info_t dev;
    yz_detect_device(root, &dev);
    assert(dev.sdk_version == 35);
    assert(strcmp(dev.android_release, "15") == 0);
    assert(dev.soc_vendor == YZ_SOC_QUALCOMM);
    assert(strcmp(dev.soc_model, "SM8550") == 0);
    assert(strcmp(dev.manufacturer, "Example") == 0);
    assert(strcmp(dev.brand, "ExampleBrand") == 0);
    assert(strcmp(dev.model, "Example Phone") == 0);
    assert(strcmp(dev.device, "example") == 0);
    assert(dev.arch[0] != '\0' && dev.kernel_release[0] != '\0');
    assert((dev.capabilities & YZ_CAP_SYSCTL_PRINTK) != 0);
    assert((dev.capabilities & YZ_CAP_FTRACE) != 0);
    assert((dev.capabilities & YZ_CAP_WAKEUP_SYSFS) != 0);

    (void)snprintf(path, sizeof(path), "%s/system/build.prop", root);
    write_text(path, "ro.mediatek.platform=MT6789\nro.product.vendor.brand=VendorBrand\n"
                     "ro.product.vendor.model=Vendor Phone\n");
    yz_detect_device(root, &dev);
    assert(dev.soc_vendor == YZ_SOC_MEDIATEK);
    assert(strcmp(dev.soc_platform, "MT6789") == 0);
    assert(strcmp(dev.brand, "VendorBrand") == 0);
    assert(strcmp(dev.model, "Vendor Phone") == 0);

    char rm_cmd[YZ_MAX_PATH + 32];
    (void)snprintf(rm_cmd, sizeof(rm_cmd), "rm -rf %s", root);
    assert(system(rm_cmd) == 0);
    printf("[PASS] test_capability_based_device_detection\n");
}

static void test_metamodule_backends_and_empty_abort(void) {
    char root_dir[YZ_MAX_PATH];
    make_temp_template(root_dir, sizeof(root_dir), "yz_meta_");
    assert(mkdtemp(root_dir) != NULL);

    char dir_buf[YZ_MAX_PATH + 64];
    char file_buf[YZ_MAX_PATH + 128];
    char moddir[YZ_MAX_PATH + 64];

    (void)snprintf(moddir, sizeof(moddir), "%s/data/adb/modules/yinzero", root_dir);
    mkdir_p(moddir);

    (void)snprintf(dir_buf, sizeof(dir_buf), "%s/data/adb/ksu", root_dir);
    mkdir_p(dir_buf);

    yz_device_info_t dev;
    yz_detect_device(root_dir, &dev);
    assert(dev.root_mgr == YZ_ROOT_KERNELSU);
    assert(dev.has_metamodule_env == false);
    assert(yz_metamodule_prepare_stage(&dev, moddir) == YZ_ERR_UNSUPPORTED);

    (void)snprintf(dir_buf, sizeof(dir_buf), "%s/data/adb/modules/meta-vfs", root_dir);
    mkdir_p(dir_buf);
    (void)snprintf(file_buf, sizeof(file_buf), "%s/module.prop", dir_buf);
    write_text(file_buf, "id=meta-vfs\nname=KernelSU VFS Mount\nmetamodule=1\ndescription=VFS mount\n");
    (void)snprintf(file_buf, sizeof(file_buf), "%s/data/adb/metamodule", root_dir);
    assert(symlink("modules/meta-vfs", file_buf) == 0);

    yz_detect_device(root_dir, &dev);
    assert(dev.has_metamodule_env == true);
    assert(dev.mount_mode == YZ_MOUNT_METAMODULE_GENERIC);
    assert(yz_metamodule_prepare_stage(&dev, moddir) == YZ_OK);

    char rm_cmd[YZ_MAX_PATH + 32];
    (void)snprintf(rm_cmd, sizeof(rm_cmd), "rm -rf %s", root_dir);
    assert(system(rm_cmd) == 0);
    printf("[PASS] test_metamodule_backends_and_empty_abort\n");
}

static void test_aggressive_elf_stubbing_and_lifecycle(void) {
    char root_dir[YZ_MAX_PATH];
    make_temp_template(root_dir, sizeof(root_dir), "yz_root_");
    assert(mkdtemp(root_dir) != NULL);

    char p1[YZ_MAX_PATH + 128];
    char p2[YZ_MAX_PATH + 256];
    char moddir[YZ_MAX_PATH + 64];
    char datadir[YZ_MAX_PATH + 64];

    (void)snprintf(moddir, sizeof(moddir), "%s/data/adb/modules/yinzero", root_dir);
    (void)snprintf(datadir, sizeof(datadir), "%s/data/adb/yinzero", root_dir);
    mkdir_p(moddir);
    mkdir_p(datadir);

    /* Use the real compiled ELF, not a magic-prefix mock. */
    (void)snprintf(p1, sizeof(p1), "%s/bin", moddir);
    mkdir_p(p1);
    (void)snprintf(p2, sizeof(p2), "%s/yinzero-stub", p1);
    FILE *in = fopen("build/host/yinzero-stub", "rb");
    FILE *out = fopen(p2, "wb");
    assert(in != NULL && out != NULL);
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) assert(fwrite(buf, 1, n, out) == n);
    assert(!ferror(in));
    fclose(in);
    assert(fclose(out) == 0);

    /* Create mock target binaries across /system/bin and /vendor/bin */
    (void)snprintf(p1, sizeof(p1), "%s/system/bin", root_dir);
    mkdir_p(p1);
    (void)snprintf(p2, sizeof(p2), "%s/logd", p1);
    write_text(p2, "ORIG_LOGD");
    (void)snprintf(p2, sizeof(p2), "%s/tombstoned", p1);
    write_text(p2, "ORIG_TOMBSTONED");
    (void)snprintf(p2, sizeof(p2), "%s/sh", p1);
    write_text(p2, "ORIG_SH");
    (void)snprintf(p2, sizeof(p2), "%s/atrace", p1);
    write_text(p2, "ORIG_ATRACE");
    assert(chmod(p2, 0755) == 0);
    (void)snprintf(p2, sizeof(p2), "%s/bugreport", p1);
    write_text(p2, "ORIG_BUGREPORT");
    assert(chmod(p2, 0755) == 0);
    (void)snprintf(p2, sizeof(p2), "%s/dmesg", p1);
    write_text(p2, "ORIG_DMESG");
    assert(chmod(p2, 0755) == 0);
    (void)snprintf(p2, sizeof(p2), "%s/simpleperf", p1);
    assert(symlink("toybox", p2) == 0); /* Never replace a multicall symlink. */

    (void)snprintf(p1, sizeof(p1), "%s/product/bin", root_dir);
    mkdir_p(p1);
    (void)snprintf(p2, sizeof(p2), "%s/simpleperf", p1);
    write_text(p2, "ORIG_SIMPLEPERF");
    assert(chmod(p2, 0755) == 0);

    (void)snprintf(p1, sizeof(p1), "%s/vendor/bin", root_dir);
    mkdir_p(p1);
    (void)snprintf(p2, sizeof(p2), "%s/mobile_log_d", p1);
    write_text(p2, "ORIG_MTK_LOG");

    (void)snprintf(p1, sizeof(p1), "%s/system/build.prop", root_dir);
    write_text(p1, "ro.build.version.sdk=34\nro.build.version.release=14\nro.board.platform=mt6895\n");

    (void)snprintf(p1, sizeof(p1), "%s/data/adb/ksu", root_dir);
    mkdir_p(p1);
    (void)snprintf(p1, sizeof(p1), "%s/data/adb/modules/meta-overlayfs", root_dir);
    mkdir_p(p1);
    (void)snprintf(p2, sizeof(p2), "%s/module.prop", p1);
    write_text(p2, "id=meta-overlayfs\nname=OverlayFS Metamodule\nmetamodule=1\n");
    (void)snprintf(p2, sizeof(p2), "%s/data/adb/metamodule", root_dir);
    assert(symlink("modules/meta-overlayfs", p2) == 0);

    (void)snprintf(p1, sizeof(p1), "%s/proc/sys/kernel", root_dir);
    mkdir_p(p1);
    (void)snprintf(p2, sizeof(p2), "%s/printk", p1);
    write_text(p2, "7 4 1 7\n");

    yz_device_info_t dev;
    yz_detect_device(root_dir, &dev);
    assert(dev.soc_vendor == YZ_SOC_MEDIATEK);
    assert(dev.has_metamodule_env == true);

    yz_config_t cfg;
    yz_config_set_defaults(&cfg);

    yz_apply_stats_t stats;
    memset(&stats, 0, sizeof(stats));
    yz_logger_stub_all_binaries(&dev, &cfg, moddir, &stats);
    assert(stats.binaries_stubbed == 1); /* Only the optional regular simpleperf executable. */

    (void)snprintf(p2, sizeof(p2), "%s/system/bin/logd", moddir);
    assert(access(p2, F_OK) != 0);
    (void)snprintf(p2, sizeof(p2), "%s/system/bin/tombstoned", moddir);
    assert(access(p2, F_OK) != 0);
    (void)snprintf(p2, sizeof(p2), "%s/system/vendor/bin/mobile_log_d", moddir);
    assert(access(p2, F_OK) != 0);
    (void)snprintf(p2, sizeof(p2), "%s/system/bin/atrace", moddir);
    assert(access(p2, F_OK) != 0); /* Android tracing remains available. */
    (void)snprintf(p2, sizeof(p2), "%s/system/bin/bugreport", moddir);
    assert(access(p2, F_OK) != 0);
    (void)snprintf(p2, sizeof(p2), "%s/system/bin/dmesg", moddir);
    assert(access(p2, F_OK) != 0);
    (void)snprintf(p2, sizeof(p2), "%s/system/bin/simpleperf", moddir);
    assert(access(p2, F_OK) != 0);
    (void)snprintf(p2, sizeof(p2), "%s/system/product/bin/simpleperf", moddir);
    assert(access(p2, X_OK) == 0);
    (void)snprintf(p2, sizeof(p2), "%s/system/bin/sh", moddir);
    assert(access(p2, F_OK) != 0);

    assert(yz_metamodule_prepare_stage(&dev, moddir) == YZ_OK);
    (void)snprintf(p2, sizeof(p2), "%s/skip_mount", moddir);
    assert(access(p2, F_OK) != 0); /* skip_mount removed because overlay stubs exist */

    cfg.printk_level = 0; /* Legacy aggressive threshold is clamped to warnings. */
    yz_logger_apply_early(&dev, &cfg, &stats);
    assert(stats.sysfs_applied >= 1);
    (void)snprintf(p2, sizeof(p2), "%s/proc/sys/kernel/printk", root_dir);
    FILE *printk = fopen(p2, "r");
    assert(printk != NULL);
    char printk_value[64] = {0};
    assert(fgets(printk_value, sizeof(printk_value), printk) != NULL);
    assert(fclose(printk) == 0);
    assert(strcmp(printk_value, "5 0 0 0\n") == 0);

    yz_uninstall_cleanup(&dev, datadir);
    assert(access(datadir, F_OK) != 0);

    char rm_cmd[YZ_MAX_PATH + 32];
    (void)snprintf(rm_cmd, sizeof(rm_cmd), "rm -rf %s", root_dir);
    assert(system(rm_cmd) == 0);
    printf("[PASS] test_aggressive_elf_stubbing_and_lifecycle\n");
}

int main(void) {
    test_logd_control();
    test_config_validation_and_recovery();
    test_capability_based_device_detection();
    test_metamodule_backends_and_empty_abort();
    test_aggressive_elf_stubbing_and_lifecycle();
    printf("=== All YinZero Universal safety tests passed ===\n");
    return 0;
}
