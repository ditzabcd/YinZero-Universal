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
    /* Legacy cleanup setting is ignored; diagnostic and vendor data are preserved. */
    (void)dev;
    (void)cfg;
    (void)stats;
}

void yz_uninstall_cleanup(const yz_device_info_t *dev, const char *data_dir) {
    yz_wakelock_restore_all(dev);
    if (data_dir != NULL && data_dir[0] != '\0') {
        clean_dir_contents(data_dir, NULL);
        (void)rmdir(data_dir);
    }
}
