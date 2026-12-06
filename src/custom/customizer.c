#include "yinzero.h"

#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void clean_dir_contents(const char *dir_path, yz_apply_stats_t *stats) {
    DIR *d = opendir(dir_path);
    if (d == NULL) {
        return;
    }
    struct dirent *ent;
    char child[YZ_MAX_PATH];
    while ((ent = readdir(d)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        (void)snprintf(child, sizeof(child), "%s/%s", dir_path, ent->d_name);
        struct stat st;
        if (lstat(child, &st) != 0) {
            continue;
        }
        if (S_ISDIR(st.st_mode)) {
            clean_dir_contents(child, stats);
            if (rmdir(child) == 0 && stats != NULL) {
                stats->paths_cleaned++;
            }
        } else {
            if (unlink(child) == 0 && stats != NULL) {
                stats->paths_cleaned++;
            }
        }
    }
    closedir(d);
}

void yz_customizer_run(const yz_device_info_t *dev, const yz_config_t *cfg, yz_apply_stats_t *stats) {
    if (dev == NULL || cfg == NULL || cfg->enabled == 0) {
        return;
    }

    if (cfg->clean_stale_logs) {
        const char *stale_dirs[] = {
            "/data/mtklog",
            "/data/vendor/mtklog",
            "/data/vendor/dmesg",
            "/data/vendor/ramdump",
            "/data/ylog",
            "/data/slog"
        };
        char resolved[YZ_MAX_PATH];
        for (size_t i = 0; i < sizeof(stale_dirs) / sizeof(stale_dirs[0]); i++) {
            yz_resolve_path(dev->sys_root, stale_dirs[i], resolved, sizeof(resolved));
            clean_dir_contents(resolved, stats);
        }

        if (!cfg->preserve_crash_logs) {
            yz_resolve_path(dev->sys_root, "/data/system/dropbox", resolved, sizeof(resolved));
            clean_dir_contents(resolved, stats);
            yz_resolve_path(dev->sys_root, "/data/tombstones", resolved, sizeof(resolved));
            clean_dir_contents(resolved, stats);
        }
    }
}

void yz_uninstall_cleanup(const yz_device_info_t *dev, const char *data_dir) {
    yz_wakelock_restore_all(dev);
    if (data_dir != NULL && data_dir[0] != '\0') {
        clean_dir_contents(data_dir, NULL);
        (void)rmdir(data_dir);
    }
}
