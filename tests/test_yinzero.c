#include "yinzero.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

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

static void test_config_validation_and_recovery(void) {
    char tmp_dir[] = "/tmp/yz_cfg_XXXXXX";
    assert(mkdtemp(tmp_dir) != NULL);

    char conf[YZ_MAX_PATH];
    char bak[YZ_MAX_PATH];
    (void)snprintf(conf, sizeof(conf), "%s/yinzero.conf", tmp_dir);
    (void)snprintf(bak, sizeof(bak), "%s/yinzero.conf.bak", tmp_dir);

    yz_config_t cfg;
    yz_config_set_defaults(&cfg);
    cfg.printk_level = 3;
    cfg.wakelock_threshold_ms = 30000;
    assert(yz_config_validate(&cfg) == YZ_OK);
    assert(yz_config_save_atomic(conf, &cfg) == YZ_OK);
    assert(yz_config_save_atomic(bak, &cfg) == YZ_OK);

    write_text(conf, "printk_level=999\ncorrupted_entry\n");

    yz_config_t recovered;
    assert(yz_config_load_with_recovery(conf, bak, &recovered) == YZ_OK);
    assert(recovered.printk_level == 3);
    assert(recovered.wakelock_threshold_ms == 30000);
    assert(recovered.preserve_crash_logs == 1);

    (void)unlink(conf);
    (void)unlink(bak);
    (void)rmdir(tmp_dir);
    printf("[PASS] test_config_validation_and_recovery\n");
}

static void test_protected_logs_and_wakelocks(void) {
    assert(yz_is_protected_service("logd") == true);
    assert(yz_is_protected_service("tombstoned") == true);
    assert(yz_is_protected_service("crash_dump64") == true);
    assert(yz_is_protected_service("debuggerd64") == true);
    assert(yz_is_protected_service("auditd") == true);
    assert(yz_is_protected_service("mobile_log_d") == false);
    assert(yz_is_protected_service("tcpdump") == false);

    assert(yz_is_protected_property("logd.disable") == true);
    assert(yz_is_protected_property("persist.sys.disable.tombstones") == true);
    assert(yz_is_protected_property("ro.audit.log") == true);
    assert(yz_is_protected_property("persist.sys.disable_rescue") == true);
    assert(yz_is_protected_property("debug.hwui.level") == false);

    assert(yz_is_protected_wakeup_source("alarmtimer.0.auto") == true);
    assert(yz_is_protected_wakeup_source("modem_ccci_ipc") == true);
    assert(yz_is_protected_wakeup_source("usb_charger_ws") == true);
    assert(yz_is_protected_wakeup_source("thermal_tsens_ws") == true);
    assert(yz_is_protected_wakeup_source("PowerManagerService.WakeLocks") == true);
    assert(yz_is_protected_wakeup_source("wlan_rx_wake_verbose") == false);

    assert(yz_is_protected_package("android") == true);
    assert(yz_is_protected_package("com.android.deskclock") == true);
    assert(yz_is_protected_package("com.android.phone") == true);
    assert(yz_is_protected_package("com.example.noisyapp") == false);
    printf("[PASS] test_protected_logs_and_wakelocks\n");
}

static void test_metamodule_backends_and_empty_abort(void) {
    char root_dir[] = "/tmp/yz_meta_XXXXXX";
    assert(mkdtemp(root_dir) != NULL);

    char dir_buf[YZ_MAX_PATH + 64];
    char file_buf[YZ_MAX_PATH + 128];
    char moddir[YZ_MAX_PATH + 64];

    (void)snprintf(moddir, sizeof(moddir), "%s/data/adb/modules/yinzero", root_dir);
    mkdir_p(moddir);

    /* Case 1: KernelSU with EMPTY / missing metamodule -> MUST abort (YZ_ERR_UNSUPPORTED) */
    (void)snprintf(dir_buf, sizeof(dir_buf), "%s/data/adb/ksu", root_dir);
    mkdir_p(dir_buf);

    yz_device_info_t dev;
    yz_detect_device(root_dir, &dev);
    assert(dev.root_mgr == YZ_ROOT_KERNELSU);
    assert(dev.has_metamodule_env == false);
    assert(dev.mount_mode == YZ_MOUNT_NONE);
    assert(yz_metamodule_prepare_stage(&dev, moddir) == YZ_ERR_UNSUPPORTED);

    /* Case 2: Metamodule VFS / SUSFS installed */
    (void)snprintf(dir_buf, sizeof(dir_buf), "%s/data/adb/metamodule", root_dir);
    mkdir_p(dir_buf);
    (void)snprintf(file_buf, sizeof(file_buf), "%s/module.prop", dir_buf);
    write_text(file_buf, "id=meta-vfs\nname=KernelSU VFS Mount\nmetamodule=1\ndescription=VFS mount backend\n");

    yz_detect_device(root_dir, &dev);
    assert(dev.has_metamodule_env == true);
    assert(dev.mount_mode == YZ_MOUNT_METAMODULE_VFS);
    assert(strcmp(dev.metamodule_id, "meta-vfs") == 0);
    assert(yz_metamodule_prepare_stage(&dev, moddir) == YZ_OK);

    /* Case 3: Metamodule Magic Mount installed */
    write_text(file_buf, "id=meta-magic_mount\nname=Magic Mount Metamodule\nmetamodule=1\ndescription=Magic mount\n");
    yz_detect_device(root_dir, &dev);
    assert(dev.has_metamodule_env == true);
    assert(dev.mount_mode == YZ_MOUNT_METAMODULE_MAGIC);
    assert(yz_metamodule_prepare_stage(&dev, moddir) == YZ_OK);

    /* Case 4: Metamodule OverlayFS installed */
    write_text(file_buf, "id=meta-overlayfs\nname=OverlayFS Metamodule\nmetamodule=1\ndescription=OverlayFS mount\n");
    yz_detect_device(root_dir, &dev);
    assert(dev.has_metamodule_env == true);
    assert(dev.mount_mode == YZ_MOUNT_METAMODULE_OVERLAY);
    assert(yz_metamodule_prepare_stage(&dev, moddir) == YZ_OK);

    /* Case 5: Metamodule disabled -> MUST abort again */
    (void)snprintf(file_buf, sizeof(file_buf), "%s/disable", dir_buf);
    write_text(file_buf, "");
    yz_detect_device(root_dir, &dev);
    assert(dev.has_metamodule_env == false);
    assert(yz_metamodule_prepare_stage(&dev, moddir) == YZ_ERR_UNSUPPORTED);

    char rm_cmd[YZ_MAX_PATH + 32];
    (void)snprintf(rm_cmd, sizeof(rm_cmd), "rm -rf %s", root_dir);
    assert(system(rm_cmd) == 0);
    printf("[PASS] test_metamodule_backends_and_empty_abort\n");
}

static void test_mock_android_lifecycle_and_missing_features(void) {
    char root_dir[] = "/tmp/yz_root_XXXXXX";
    assert(mkdtemp(root_dir) != NULL);

    char p1[YZ_MAX_PATH + 64];
    char p2[YZ_MAX_PATH + 128];
    char moddir[YZ_MAX_PATH + 64];
    char datadir[YZ_MAX_PATH + 64];
    char skip_path[YZ_MAX_PATH + 128];

    (void)snprintf(moddir, sizeof(moddir), "%s/data/adb/modules/yinzero", root_dir);
    (void)snprintf(datadir, sizeof(datadir), "%s/data/adb/yinzero", root_dir);
    mkdir_p(moddir);
    mkdir_p(datadir);

    (void)snprintf(p1, sizeof(p1), "%s/system", root_dir);
    mkdir_p(p1);
    (void)snprintf(p1, sizeof(p1), "%s/system/build.prop", root_dir);
    write_text(p1,
               "ro.build.version.sdk=34\n"
               "ro.build.version.release=14\n"
               "ro.board.platform=kalama\n"
               "ro.product.manufacturer=Xiaomi\n"
               "ro.product.brand=POCO\n");

    (void)snprintf(p1, sizeof(p1), "%s/data/adb/ksu", root_dir);
    mkdir_p(p1);
    (void)snprintf(p1, sizeof(p1), "%s/data/adb/metamodule", root_dir);
    mkdir_p(p1);
    (void)snprintf(p2, sizeof(p2), "%s/module.prop", p1);
    write_text(p2, "id=meta-overlayfs\nname=OverlayFS Metamodule\nmetamodule=1\n");

    (void)snprintf(p1, sizeof(p1), "%s/proc", root_dir);
    mkdir_p(p1);
    (void)snprintf(p1, sizeof(p1), "%s/proc/filesystems", root_dir);
    write_text(p1, "nodev\toverlay\n");

    (void)snprintf(p1, sizeof(p1), "%s/proc/sys/kernel", root_dir);
    mkdir_p(p1);
    (void)snprintf(p1, sizeof(p1), "%s/proc/sys/kernel/printk", root_dir);
    write_text(p1, "7 4 1 7\n");
    (void)snprintf(p1, sizeof(p1), "%s/proc/sys/kernel/random", root_dir);
    mkdir_p(p1);
    (void)snprintf(p1, sizeof(p1), "%s/proc/sys/kernel/random/boot_id", root_dir);
    write_text(p1, "11111111-2222-3333-4444-555555555555\n");

    (void)snprintf(p1, sizeof(p1), "%s/sys/class/wakeup/wakeup0", root_dir);
    mkdir_p(p1);
    (void)snprintf(p2, sizeof(p2), "%s/name", p1);
    write_text(p2, "alarmtimer");
    (void)snprintf(p2, sizeof(p2), "%s/total_time_ms", p1);
    write_text(p2, "120000");

    (void)snprintf(p1, sizeof(p1), "%s/sys/class/wakeup/wakeup1", root_dir);
    mkdir_p(p1);
    (void)snprintf(p2, sizeof(p2), "%s/name", p1);
    write_text(p2, "diag_verbose_ws");
    (void)snprintf(p2, sizeof(p2), "%s/total_time_ms", p1);
    write_text(p2, "95000");

    yz_device_info_t dev;
    yz_detect_device(root_dir, &dev);
    assert(dev.sdk_version == 34);
    assert(dev.soc_vendor == YZ_SOC_QUALCOMM);
    assert(dev.root_mgr == YZ_ROOT_KERNELSU);
    assert(dev.has_metamodule_env == true);
    assert(dev.mount_mode == YZ_MOUNT_METAMODULE_OVERLAY);
    assert((dev.capabilities & YZ_CAP_SYSCTL_PRINTK) != 0);
    assert((dev.capabilities & YZ_CAP_FTRACE) == 0);

    yz_config_t cfg;
    yz_config_set_defaults(&cfg);

    yz_apply_stats_t stats;
    memset(&stats, 0, sizeof(stats));
    yz_logger_apply_early(&dev, &cfg, &stats);
    assert(stats.sysfs_applied >= 1);
    assert(stats.sysfs_skipped >= 1);

    yz_wakelock_optimize(&dev, &cfg, &stats);
    assert(stats.wakeup_sources_scanned == 2);
    assert(stats.wakeup_protected == 1);
    assert(stats.wakeup_offenders_logged == 1);

    assert(yz_metamodule_prepare_stage(&dev, moddir) == YZ_OK);
    (void)snprintf(skip_path, sizeof(skip_path), "%s/skip_mount", moddir);
    assert(access(skip_path, F_OK) == 0);

    yz_uninstall_cleanup(&dev, datadir);
    assert(access(datadir, F_OK) != 0);

    char rm_cmd[YZ_MAX_PATH + 32];
    (void)snprintf(rm_cmd, sizeof(rm_cmd), "rm -rf %s", root_dir);
    assert(system(rm_cmd) == 0);
    printf("[PASS] test_mock_android_lifecycle_and_missing_features\n");
}

int main(void) {
    test_config_validation_and_recovery();
    test_protected_logs_and_wakelocks();
    test_metamodule_backends_and_empty_abort();
    test_mock_android_lifecycle_and_missing_features();
    printf("=== All YinZero Universal tests passed ===\n");
    return 0;
}
