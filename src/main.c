#include "yinzero.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Historical name retained for compatibility: every command is a one-shot. */
int main(int argc, char **argv) {
    if (!yz_quiet_stdio()) return 1;
    if (argc < 2) return 2;
    const char *cmd = argv[1];
    const char *moddir = "/data/adb/modules/yinzero";
    const char *datadir = YZ_DATA_DIR;
    const char *sysroot = "";
    for (int i = 2; i < argc; i++) {
        if (i + 1 >= argc) return 2;
        if (strcmp(argv[i], "--moddir") == 0) moddir = argv[++i];
        else if (strcmp(argv[i], "--datadir") == 0) datadir = argv[++i];
        else if (strcmp(argv[i], "--sysroot") == 0) sysroot = argv[++i];
        else return 2;
    }
    if (strcmp(cmd, "version") == 0) return 0;
    const char *commands[] = { "customize", "post-fs-data", "service", "action",
                               "uninstall", "status", "restore", "reset-config" };
    bool known = false;
    for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++) {
        if (strcmp(cmd, commands[i]) == 0) known = true;
    }
    if (!known) return 2;
    if (moddir[0] != '/' || datadir[0] != '/' || strcmp(datadir, "/") == 0 ||
        strlen(moddir) >= YZ_MAX_PATH || strlen(datadir) >= YZ_MAX_PATH ||
        strlen(sysroot) >= YZ_MAX_PATH) return 2;

    yz_device_info_t dev;
    yz_detect_device(sysroot, &dev);
    if (strcmp(cmd, "status") == 0) {
        return dev.mount_mode == YZ_MOUNT_NONE ? 3 : 0;
    }
    if (strcmp(cmd, "uninstall") == 0) {
        yz_uninstall_cleanup(&dev, datadir);
        return 0;
    }
    char conf[YZ_MAX_PATH + 32], bak[YZ_MAX_PATH + 32], guard[YZ_MAX_PATH + 32];
    (void)snprintf(conf, sizeof(conf), "%s/yinzero.conf", datadir);
    (void)snprintf(bak, sizeof(bak), "%s/yinzero.conf.bak", datadir);
    (void)snprintf(guard, sizeof(guard), "%s/.boot_guard", datadir);
    char flag[YZ_MAX_PATH + 32];
    (void)snprintf(flag, sizeof(flag), "%s/disable", moddir);
    if (access(flag, F_OK) == 0) return 0;
    (void)snprintf(flag, sizeof(flag), "%s/remove", moddir);
    if (access(flag, F_OK) == 0) return 0;

    if (strcmp(cmd, "customize") == 0 && yz_metamodule_prepare_stage(&dev, moddir) != YZ_OK)
        return 3;
    (void)mkdir(datadir, 0700);
    if (strcmp(cmd, "restore") == 0)
        return yz_config_restore_backup(conf, bak) == YZ_OK ? 0 : 1;
    yz_config_t cfg;
    if (strcmp(cmd, "reset-config") == 0) {
        yz_config_set_defaults(&cfg);
        if (yz_config_save_atomic(conf, &cfg) != YZ_OK) return 1;
        return yz_config_save_atomic(bak, &cfg) == YZ_OK ? 0 : 1;
    }
    if (yz_config_load_with_recovery(conf, bak, &cfg) != YZ_OK) return 1;
    /* Remove only the old YinZero logger's own files during migration. */
    (void)snprintf(flag, sizeof(flag), "%s/yinzero.log", datadir);
    (void)unlink(flag);
    (void)snprintf(flag, sizeof(flag), "%s/yinzero.log.old", datadir);
    (void)unlink(flag);
    if (!cfg.enabled) {
        yz_boot_guard_disarm(guard);
        return 0;
    }
    yz_apply_stats_t stats = {0};
    if (strcmp(cmd, "customize") == 0) {
        yz_logger_stub_all_binaries(&dev, &cfg, moddir, &stats);
        return yz_metamodule_prepare_stage(&dev, moddir) == YZ_OK ? 0 : 3;
    }
    if (strcmp(cmd, "post-fs-data") == 0) {
        if (!yz_boot_guard_check_and_arm(sysroot, guard, moddir)) return 0;
        (void)yz_metamodule_prepare_stage(&dev, moddir);
        yz_logger_apply_early(&dev, &cfg, &stats);
        return 0;
    }
    yz_logger_apply_late(&dev, &cfg, &stats);
    yz_customizer_run(&dev, &cfg, &stats);
    if (strcmp(cmd, "action") == 0) {
        yz_logger_apply_early(&dev, &cfg, &stats);
        yz_wakelock_optimize(&dev, &cfg, &stats);
    } else {
        yz_boot_guard_disarm(guard);
    }
    return 0;
}
