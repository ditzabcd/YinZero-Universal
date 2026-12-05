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

static bool copy_file_binary(const char *src, const char *dst) {
    FILE *in = fopen(src, "rb");
    if (in == NULL) {
        return false;
    }
    FILE *out = fopen(dst, "wb");
    if (out == NULL) {
        fclose(in);
        return false;
    }
    char buf[8192];
    size_t n;
    bool ok = true;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) {
            ok = false;
            break;
        }
    }
    fclose(in);
    if (fclose(out) != 0) {
        ok = false;
    }
    return ok;
}

static void apply_universal_fonts(const char *sys_root, const char *moddir) {
    if (moddir == NULL || moddir[0] == '\0') {
        return;
    }
    char src_ttf[YZ_MAX_PATH];
    (void)snprintf(src_ttf, sizeof(src_ttf), "%s/system/fonts/Roboto-Regular.ttf", moddir);
    struct stat st;
    if (stat(src_ttf, &st) != 0 || st.st_size <= 0) {
        return;
    }

    const char *aosp_targets[] = {
        "RobotoFlex-Regular.ttf",
        "RobotoStatic-Regular.ttf",
        "SourceSansPro-Regular.ttf",
        "SourceSansPro-SemiBold.ttf",
        "SourceSansPro-Bold.ttf",
        "NotoSerif-Regular.ttf",
        "NotoSerif-Bold.ttf",
        "DroidSansMono.ttf"
    };
    char dst_ttf[YZ_MAX_PATH];
    for (size_t i = 0; i < sizeof(aosp_targets) / sizeof(aosp_targets[0]); i++) {
        (void)snprintf(dst_ttf, sizeof(dst_ttf), "%s/system/fonts/%s", moddir, aosp_targets[i]);
        if (copy_file_binary(src_ttf, dst_ttf)) {
            (void)chmod(dst_ttf, 0644);
        }
    }

    char font_cache[YZ_MAX_PATH];
    yz_resolve_path(sys_root, "/data/fonts/files", font_cache, sizeof(font_cache));
    clean_dir_contents(font_cache, NULL);
}

void yz_customizer_run(const yz_device_info_t *dev, const yz_config_t *cfg,
                       const char *moddir, yz_apply_stats_t *stats) {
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

    if (cfg->font_override) {
        apply_universal_fonts(dev->sys_root, moddir);
    }
}

void yz_uninstall_cleanup(const yz_device_info_t *dev, const char *data_dir) {
    yz_wakelock_restore_all(dev);
    if (data_dir != NULL && data_dir[0] != '\0') {
        clean_dir_contents(data_dir, NULL);
        (void)rmdir(data_dir);
    }
}
