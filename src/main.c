#include "yinzero.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *known_value(const char *value) {
    return value[0] != '\0' ? value : "Unknown (not reported by ROM)";
}

static void report_device(const yz_device_info_t *dev) {
    fprintf(stdout, "YinZero %s\nBrand: %s\nManufacturer: %s\nModel: %s\nDevice: %s\n",
            YZ_VERSION_STR, known_value(dev->brand), known_value(dev->manufacturer),
            known_value(dev->model), known_value(dev->device));
    fprintf(stdout, "Chipset: %s / %s\nPlatform: %s\nAndroid: %s (API %d)\nKernel: %s\n",
            yz_soc_vendor_name(dev->soc_vendor), known_value(dev->soc_model),
            known_value(dev->soc_platform), dev->android_release, dev->sdk_version,
            known_value(dev->kernel_release));
    fprintf(stdout, "Auto-selected ABI: %s\nRoot: %s\nMount: %s\n",
            dev->arch, yz_root_mgr_name(dev->root_mgr), yz_mount_mode_name(dev->mount_mode));
    fprintf(stdout, "Available controls: silent Android tags; kernel console %s\n",
            dev->capabilities & YZ_CAP_SYSCTL_PRINTK ? "available" : "unavailable");
}

/* Historical name retained for compatibility: every command is a one-shot. */
int main(int argc, char **argv) {
    if (argc < 2) return 2;
    const char *cmd = argv[1];
    bool interactive = strcmp(cmd, "customize") == 0 || strcmp(cmd, "action") == 0 ||
                       strcmp(cmd, "status") == 0;
    if (!interactive && !yz_quiet_stdio()) return 1;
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
    if (interactive) report_device(&dev);
    if (strcmp(cmd, "status") == 0) {
        char value[16];
        fprintf(stdout, "Android log.tag: %s\n",
                yz_prop_get(&dev, "log.tag", value, sizeof(value)) ? value : "unavailable");
        char state[32];
        fprintf(stdout, "logd state: %s\n",
                yz_prop_get(&dev, "init.svc.logd", state, sizeof(state)) ? state : "unavailable");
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
    if (access(flag, F_OK) == 0) {
        if (interactive) fprintf(stdout, "Module disabled; no changes applied.\n");
        return 0;
    }
    (void)snprintf(flag, sizeof(flag), "%s/remove", moddir);
    if (access(flag, F_OK) == 0) {
        if (interactive) fprintf(stdout, "Module pending removal; no changes applied.\n");
        return 0;
    }

    if (strcmp(cmd, "customize") == 0 && yz_metamodule_prepare_stage(&dev, moddir) != YZ_OK) {
        fprintf(stdout, "Installation failed: mount unavailable. KernelSU/APatch need an active metamodule.\n");
        return 3;
    }
    (void)mkdir(datadir, 0700);
    if (strcmp(cmd, "restore") == 0)
        return yz_config_restore_backup(conf, bak) == YZ_OK ? 0 : 1;
    yz_config_t cfg;
    if (strcmp(cmd, "reset-config") == 0) {
        yz_config_set_defaults(&cfg);
        if (yz_config_save_atomic(conf, &cfg) != YZ_OK) return 1;
        return yz_config_save_atomic(bak, &cfg) == YZ_OK ? 0 : 1;
    }
    if (yz_config_load_with_recovery(conf, bak, &cfg) != YZ_OK) {
        if (interactive) fprintf(stdout, "Failed to load or save configuration.\n");
        return 1;
    }
    /* Remove only the old YinZero logger's own files during migration. */
    (void)snprintf(flag, sizeof(flag), "%s/yinzero.log", datadir);
    (void)unlink(flag);
    (void)snprintf(flag, sizeof(flag), "%s/yinzero.log.old", datadir);
    (void)unlink(flag);
    if (!cfg.enabled) {
        if (interactive) fprintf(stdout, "Configuration enabled=0; no controls applied.\n");
        yz_boot_guard_disarm(guard);
        return 0;
    }
    if (interactive) {
        fprintf(stdout, "Selected: silent tags; kernel trim=%d; simpleperf overlay=%d; stop logd=%d\n",
                cfg.trim_kernel_printk, cfg.stub_binaries, cfg.disable_logd);
        if (cfg.disable_logd)
            fprintf(stdout, "Warning: stopping logd reduces Android diagnostics, including crash log collection.\n");
    }
    yz_apply_stats_t stats = {0};
    if (strcmp(cmd, "customize") == 0) {
        yz_logger_stub_all_binaries(&dev, &cfg, moddir, &stats);
        bool ok = yz_metamodule_prepare_stage(&dev, moddir) == YZ_OK;
        fprintf(stdout, "simpleperf overlays staged: %zu\n%s\n", stats.binaries_stubbed,
                ok ? "Installation prepared. Reboot to activate properties and overlays." : "Overlay preparation failed.");
        return ok ? 0 : 3;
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
        fprintf(stdout, "Kernel controls verified: %zu; skipped/unverified: %zu\n"
                        "Silent tag properties verified: %zu; skipped/unverified: %zu\n"
                        "logd stop requests accepted: %zu\n"
                        "Action complete. Overlays are activated at boot.\n"
                        "Per-tag overrides, kernel, audit and vendor logs may remain.\n",
                stats.sysfs_applied, stats.sysfs_skipped, stats.props_applied, stats.props_skipped,
                stats.logd_stop_requested);
        char state[32];
        fprintf(stdout, "logd current state: %s\n",
                yz_prop_get(&dev, "init.svc.logd", state, sizeof(state)) ? state : "unavailable");
    } else {
        yz_boot_guard_disarm(guard);
    }
    return 0;
}
