#include "yinzero.h"

#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static bool contains_token_ci(const char *haystack, const char *needle) {
    if (haystack == NULL || needle == NULL || *needle == '\0') {
        return false;
    }
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p != '\0'; p++) {
        size_t i = 0;
        while (i < nlen && p[i] != '\0' &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) {
            return true;
        }
    }
    return false;
}

bool yz_is_essential_system_package(const char *pkg) {
    if (pkg == NULL || pkg[0] == '\0') {
        return true;
    }
    if (strcmp(pkg, "android") == 0 ||
        strcmp(pkg, "com.android.systemui") == 0 ||
        strcmp(pkg, "com.android.settings") == 0 ||
        strcmp(pkg, "com.android.phone") == 0 ||
        strcmp(pkg, "com.android.providers.telephony") == 0 ||
        strcmp(pkg, "com.android.deskclock") == 0 ||
        strcmp(pkg, "com.google.android.deskclock") == 0) {
        return true;
    }
    if (contains_token_ci(pkg, "magisk") ||
        contains_token_ci(pkg, "kernelsu") ||
        contains_token_ci(pkg, "apatch")) {
        return true;
    }
    return false;
}

static bool read_sysfs_line(const char *path, char *out, size_t cap) {
    FILE *fp = fopen(path, "r");
    if (fp == NULL) {
        return false;
    }
    bool ok = false;
    if (fgets(out, (int)cap, fp) != NULL) {
        out[strcspn(out, "\r\n")] = '\0';
        ok = true;
    }
    fclose(fp);
    return ok;
}

static void disable_kernel_wakeup_sources(const yz_device_info_t *dev,
                                          const yz_config_t *cfg,
                                          yz_apply_stats_t *stats) {
    char wakeup_dir[YZ_MAX_PATH];
    yz_resolve_path(dev->sys_root, "/sys/class/wakeup", wakeup_dir, sizeof(wakeup_dir));

    DIR *d = opendir(wakeup_dir);
    if (d == NULL) {
        return;
    }

    struct dirent *ent;
    char node_path[YZ_MAX_PATH + 300];
    char name_buf[128];
    char time_buf[64];

    while ((ent = readdir(d)) != NULL) {
        if (strncmp(ent->d_name, "wakeup", 6) != 0) {
            continue;
        }
        (void)snprintf(node_path, sizeof(node_path), "%s/%s/name", wakeup_dir, ent->d_name);
        if (!read_sysfs_line(node_path, name_buf, sizeof(name_buf))) {
            continue;
        }
        if (stats != NULL) {
            stats->wakeup_sources_scanned++;
        }

        /* Protect power button, keypad, and RTC alarm wakeups across MediaTek/Qualcomm/Exynos/Unisoc */
        if (contains_token_ci(name_buf, "power_button") ||
            contains_token_ci(name_buf, "gpio-keys") ||
            contains_token_ci(name_buf, "qpnp_pon") ||
            contains_token_ci(name_buf, "mtk-kpd") ||
            contains_token_ci(name_buf, "alarm") ||
            contains_token_ci(name_buf, "rtc")) {
            continue;
        }

        (void)snprintf(node_path, sizeof(node_path), "%s/%s/total_time_ms", wakeup_dir, ent->d_name);
        long long total_ms = 0;
        if (read_sysfs_line(node_path, time_buf, sizeof(time_buf))) {
            total_ms = strtoll(time_buf, NULL, 10);
        }

        if (cfg->aggressive_mode || total_ms >= (long long)cfg->wakelock_threshold_ms) {
            char wake_ctrl[320];
            (void)snprintf(wake_ctrl, sizeof(wake_ctrl), "/sys/class/wakeup/%s/device/power/wakeup", ent->d_name);
            if (yz_sysfs_write_str(dev->sys_root, wake_ctrl, "disabled")) {
                if (stats != NULL) {
                    stats->wakeup_disabled++;
                }
            }
        }
    }
    closedir(d);
}

static void run_appops_cmd(const yz_device_info_t *dev, const char *pkg,
                           const char *op, const char *mode) {
    char cmd_bin[YZ_MAX_PATH];
    yz_resolve_path(dev->sys_root, "/system/bin/cmd", cmd_bin, sizeof(cmd_bin));
    if (access(cmd_bin, X_OK) != 0) {
        yz_resolve_path(dev->sys_root, "/system/bin/appops", cmd_bin, sizeof(cmd_bin));
        char *const fallback[] = { cmd_bin, "set", (char *)pkg, (char *)op, (char *)mode, NULL };
        (void)yz_run_quiet(fallback);
        return;
    }
    char *const args[] = { cmd_bin, "appops", "set", (char *)pkg, (char *)op, (char *)mode, NULL };
    (void)yz_run_quiet(args);
}

static void tune_all_package_wakelocks(const yz_device_info_t *dev, const char *mode, yz_apply_stats_t *stats) {
    if ((dev->capabilities & YZ_CAP_APPOPS) == 0) {
        return;
    }

    char pkg_list[YZ_MAX_PATH];
    yz_resolve_path(dev->sys_root, "/data/system/packages.list", pkg_list, sizeof(pkg_list));
    FILE *fp = fopen(pkg_list, "r");
    if (fp == NULL) {
        return;
    }

    char line[512];
    while (fgets(line, sizeof(line), fp) != NULL) {
        char pkg[256] = {0};
        unsigned long uid = 0;
        if (sscanf(line, "%255s %lu", pkg, &uid) != 2) {
            continue;
        }
        if (yz_is_essential_system_package(pkg)) {
            continue;
        }
        run_appops_cmd(dev, pkg, "WAKE_LOCK", mode);
        run_appops_cmd(dev, pkg, "RUN_IN_BACKGROUND", mode);
        if (stats != NULL) {
            stats->apps_wakelock_tuned++;
        }
    }
    fclose(fp);
}

void yz_wakelock_optimize(const yz_device_info_t *dev, const yz_config_t *cfg, yz_apply_stats_t *stats) {
    if (dev == NULL || cfg == NULL || cfg->enabled == 0 || cfg->wakelock_opt == 0) {
        return;
    }

    if ((dev->capabilities & YZ_CAP_WAKEUP_SYSFS) != 0) {
        disable_kernel_wakeup_sources(dev, cfg, stats);
    }
    tune_all_package_wakelocks(dev, "ignore", stats);
}

void yz_wakelock_restore_all(const yz_device_info_t *dev) {
    if (dev == NULL) {
        return;
    }
    /* Never change every package's existing policy during a default uninstall. */
    char conf[YZ_MAX_PATH];
    yz_resolve_path(dev->sys_root, YZ_CONF_PATH, conf, sizeof(conf));
    FILE *fp = fopen(conf, "r");
    if (fp == NULL) return;
    char line[128];
    bool enabled = false;
    while (fgets(line, sizeof(line), fp) != NULL) {
        if (strcmp(line, "wakelock_opt=1\n") == 0) enabled = true;
    }
    fclose(fp);
    if (enabled) tune_all_package_wakelocks(dev, "default", NULL);
}
