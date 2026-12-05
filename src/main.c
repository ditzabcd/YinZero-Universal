#include "yinzero.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void print_usage(void) {
    printf("YinZero Universal Aggressive " YZ_VERSION_STR " (%d)\n"
           "Usage: yinzerod <command> [options]\n"
           "Commands:\n"
           "  customize      Validate metamodule, stub target binaries with yinzero-stub, and init config\n"
           "  post-fs-data   Arm bootloop guard, verify stubs, and apply aggressive kernel/prop silencer\n"
           "  service        Stop/kill logger daemons, disable wakelocks, clean logs, and disarm guard\n"
           "  action         Run on-demand aggressive cycle and print live counters\n"
           "  uninstall      Restore appops wakelocks and remove YinZero data directory\n"
           "  status         Show detected hardware/OS/metamodule capabilities and config\n"
           "  restore        Restore configuration from backup\n"
           "  reset-config   Reset configuration to aggressive defaults\n"
           "  version        Print YinZero Universal version\n"
           "Options:\n"
           "  --moddir <path>    Module directory (default: /data/adb/modules/yinzero)\n"
           "  --datadir <path>   Persistent data directory (default: /data/adb/yinzero)\n"
           "  --sysroot <path>   Optional root prefix for isolated testing\n",
           YZ_VERSION_CODE);
}

static void print_device_summary(const yz_device_info_t *dev, const yz_config_t *cfg, size_t stubbed) {
    printf("YinZero Universal Aggressive " YZ_VERSION_STR "\n"
           "  Android    : %s (SDK %d)\n"
           "  Kernel     : %s (%d.%d.%d)\n"
           "  Arch       : %s\n"
           "  SoC        : %s (%s)\n"
           "  Device     : %s %s\n"
           "  Root Mgr   : %s (resetprop=%s)\n"
           "  Metamodule : %s [%s] (%s)\n"
           "  ELF Stubs  : %zu binaries overridden with yinzero-stub\n"
           "  Config     : enabled=%d, aggressive=%d, stub_bins=%d, printk_lvl=%d, wakelock_opt=%d\n",
           dev->android_release, dev->sdk_version,
           dev->kernel_release, dev->kernel_major, dev->kernel_minor, dev->kernel_patch,
           dev->arch,
           yz_soc_vendor_name(dev->soc_vendor), dev->soc_platform,
           dev->manufacturer, dev->brand,
           yz_root_mgr_name(dev->root_mgr),
           (dev->capabilities & YZ_CAP_RESETPROP) ? "yes" : "no",
           dev->metamodule_name, dev->metamodule_id, yz_mount_mode_name(dev->mount_mode),
           stubbed,
           cfg->enabled, cfg->aggressive_mode, cfg->stub_binaries,
           cfg->printk_level, cfg->wakelock_opt);
}

int main(int argc, char **argv) {
    if (argc < 2) {
        print_usage();
        return 1;
    }

    const char *cmd = argv[1];
    const char *moddir = "/data/adb/modules/yinzero";
    const char *datadir = YZ_DATA_DIR;
    const char *sysroot = "";

    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--moddir") == 0 && (i + 1) < argc) {
            moddir = argv[++i];
        } else if (strcmp(argv[i], "--datadir") == 0 && (i + 1) < argc) {
            datadir = argv[++i];
        } else if (strcmp(argv[i], "--sysroot") == 0 && (i + 1) < argc) {
            sysroot = argv[++i];
        }
    }

    if (strcmp(cmd, "version") == 0) {
        printf("YinZero Universal Aggressive " YZ_VERSION_STR " (%d)\n", YZ_VERSION_CODE);
        return 0;
    }

    char conf_path[YZ_MAX_PATH + 32];
    char bak_path[YZ_MAX_PATH + 32];
    char log_path[YZ_MAX_PATH + 32];
    char guard_path[YZ_MAX_PATH + 32];

    (void)snprintf(conf_path, sizeof(conf_path), "%s/yinzero.conf", datadir);
    (void)snprintf(bak_path, sizeof(bak_path), "%s/yinzero.conf.bak", datadir);
    (void)snprintf(log_path, sizeof(log_path), "%s/yinzero.log", datadir);
    (void)snprintf(guard_path, sizeof(guard_path), "%s/.boot_guard", datadir);

    (void)mkdir(datadir, 0755);
    bool verbose_cli = (strcmp(cmd, "status") == 0 ||
                        strcmp(cmd, "customize") == 0 ||
                        strcmp(cmd, "action") == 0);
    yz_log_init(log_path, verbose_cli);

    yz_device_info_t dev;
    yz_detect_device(sysroot, &dev);

    yz_config_t cfg;
    (void)yz_config_load_with_recovery(conf_path, bak_path, &cfg);

    if (strcmp(cmd, "status") == 0) {
        print_device_summary(&dev, &cfg, 0);
        yz_log_close();
        return 0;
    }

    if (strcmp(cmd, "restore") == 0) {
        yz_status_t st = yz_config_restore_backup(conf_path, bak_path);
        printf("Restore backup: %s\n", (st == YZ_OK) ? "OK" : "FAILED");
        yz_log_close();
        return (st == YZ_OK) ? 0 : 1;
    }

    if (strcmp(cmd, "reset-config") == 0) {
        yz_config_set_defaults(&cfg);
        yz_status_t st = yz_config_save_atomic(conf_path, &cfg);
        (void)yz_config_save_atomic(bak_path, &cfg);
        printf("Reset config: %s\n", (st == YZ_OK) ? "OK" : "FAILED");
        yz_log_close();
        return (st == YZ_OK) ? 0 : 1;
    }

    if (strcmp(cmd, "customize") == 0) {
        yz_apply_stats_t stats;
        memset(&stats, 0, sizeof(stats));
        yz_logger_stub_all_binaries(&dev, &cfg, moddir, &stats);
        yz_status_t st = yz_metamodule_prepare_stage(&dev, moddir);
        if (st != YZ_OK) {
            fprintf(stderr, "ERROR: Metamodule tidak terdeteksi atau kosong. Instalasi dibatalkan.\n");
            yz_log_close();
            return 1;
        }
        print_device_summary(&dev, &cfg, stats.binaries_stubbed);
        yz_log_msg("INFO", "Installed YinZero Universal Aggressive " YZ_VERSION_STR " (stubbed=%zu, mount=%s)",
                   stats.binaries_stubbed, yz_mount_mode_name(dev.mount_mode));
        yz_log_close();
        return 0;
    }

    if (strcmp(cmd, "post-fs-data") == 0) {
        if (!yz_boot_guard_check_and_arm(sysroot, guard_path, moddir)) {
            yz_log_close();
            return 0;
        }
        yz_apply_stats_t stats;
        memset(&stats, 0, sizeof(stats));
        yz_logger_stub_all_binaries(&dev, &cfg, moddir, &stats);
        (void)yz_metamodule_prepare_stage(&dev, moddir);
        yz_logger_apply_early(&dev, &cfg, &stats);
        yz_log_msg("INFO", "post-fs-data complete (stubbed=%zu, sysfs=%zu, props=%zu)",
                   stats.binaries_stubbed, stats.sysfs_applied, stats.props_applied);
        yz_log_close();
        return 0;
    }

    if (strcmp(cmd, "service") == 0 || strcmp(cmd, "action") == 0) {
        yz_apply_stats_t stats;
        memset(&stats, 0, sizeof(stats));
        yz_logger_apply_early(&dev, &cfg, &stats);
        yz_logger_apply_late(&dev, &cfg, &stats);
        yz_wakelock_optimize(&dev, &cfg, &stats);
        yz_customizer_run(&dev, &cfg, moddir, &stats);
        if (strcmp(cmd, "service") == 0) {
            yz_boot_guard_disarm(guard_path);
        }
        yz_log_msg("INFO",
                   "%s complete (stopped=%zu, killed=%zu, wakeup_disabled=%zu, apps=%zu, cleaned=%zu)",
                   cmd, stats.services_stopped, stats.processes_killed,
                   stats.wakeup_disabled, stats.apps_wakelock_tuned, stats.paths_cleaned);
        if (strcmp(cmd, "action") == 0) {
            printf("YinZero Action OK: stopped=%zu, killed=%zu, wakeup_disabled=%zu, apps=%zu, cleaned=%zu\n",
                   stats.services_stopped, stats.processes_killed,
                   stats.wakeup_disabled, stats.apps_wakelock_tuned, stats.paths_cleaned);
        }
        yz_log_close();
        return 0;
    }

    if (strcmp(cmd, "uninstall") == 0) {
        yz_log_close();
        yz_uninstall_cleanup(&dev, datadir);
        return 0;
    }

    print_usage();
    yz_log_close();
    return 1;
}
