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

bool yz_is_protected_wakeup_source(const char *name) {
    if (name == NULL || name[0] == '\0') {
        return true;
    }
    const char *protected_tokens[] = {
        "alarm",
        "rtc",
        "timerfd",
        "modem",
        "ril",
        "qmi",
        "ccci",
        "rmnet",
        "ipc",
        "charger",
        "battery",
        "usb",
        "typec",
        "pd",
        "bms",
        "fg",
        "thermal",
        "tsens",
        "powermanager",
        "suspend",
        "autosleep",
        "gpio",
        "key",
        "power_button"
    };
    for (size_t i = 0; i < sizeof(protected_tokens) / sizeof(protected_tokens[0]); i++) {
        if (contains_token_ci(name, protected_tokens[i])) {
            return true;
        }
    }
    return false;
}

bool yz_is_protected_package(const char *pkg) {
    if (pkg == NULL || pkg[0] == '\0') {
        return true;
    }
    if (strcmp(pkg, "android") == 0 || strncmp(pkg, "com.android.", 12) == 0) {
        return true;
    }
    const char *protected_pkg_tokens[] = {
        "dialer",
        "telecom",
        "telephony",
        "messaging",
        "mms",
        "deskclock",
        "clock",
        "alarm",
        "gms",
        "gsf",
        "magisk",
        "kernelsu",
        "apatch"
    };
    for (size_t i = 0; i < sizeof(protected_pkg_tokens) / sizeof(protected_pkg_tokens[0]); i++) {
        if (contains_token_ci(pkg, protected_pkg_tokens[i])) {
            return true;
        }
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

static void audit_kernel_wakeup_sources(const yz_device_info_t *dev,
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

        if (yz_is_protected_wakeup_source(name_buf)) {
            if (stats != NULL) {
                stats->wakeup_protected++;
            }
            continue;
        }

        (void)snprintf(node_path, sizeof(node_path), "%s/%s/total_time_ms", wakeup_dir, ent->d_name);
        long long total_ms = 0;
        if (read_sysfs_line(node_path, time_buf, sizeof(time_buf))) {
            total_ms = strtoll(time_buf, NULL, 10);
        }

        if (total_ms >= (long long)cfg->wakelock_threshold_ms) {
            if (stats != NULL) {
                stats->wakeup_offenders_logged++;
            }
            yz_log_msg("INFO", "Wakelock audit: non-critical source '%s' held %lld ms",
                       name_buf, total_ms);
        }
    }
    closedir(d);
}

static void run_appops_wakelock(const yz_device_info_t *dev, const char *pkg, const char *mode) {
    char cmd_bin[YZ_MAX_PATH];
    yz_resolve_path(dev->sys_root, "/system/bin/cmd", cmd_bin, sizeof(cmd_bin));
    if (access(cmd_bin, X_OK) != 0) {
        return;
    }
    pid_t pid = fork();
    if (pid == 0) {
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            (void)dup2(devnull, STDOUT_FILENO);
            (void)dup2(devnull, STDERR_FILENO);
            close(devnull);
        }
        execl(cmd_bin, "cmd", "appops", "set", pkg, "WAKE_LOCK", mode, (char *)NULL);
        _exit(127);
    }
    if (pid > 0) {
        int st = 0;
        (void)waitpid(pid, &st, 0);
    }
}

static void tune_user_app_wakelocks(const yz_device_info_t *dev, const char *mode, yz_apply_stats_t *stats) {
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
        if (uid < 10000UL || yz_is_protected_package(pkg)) {
            continue;
        }
        run_appops_wakelock(dev, pkg, mode);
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
        audit_kernel_wakeup_sources(dev, cfg, stats);
    }
    tune_user_app_wakelocks(dev, "ignore", stats);
}

void yz_wakelock_restore_all(const yz_device_info_t *dev) {
    if (dev == NULL) {
        return;
    }
    tune_user_app_wakelocks(dev, "allow", NULL);
}
