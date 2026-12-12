#include "yinzero.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static bool read_key(const char *path, const char *key, char *out, size_t cap) {
    FILE *fp = fopen(path, "r");
    if (fp == NULL) return false;
    char line[512];
    bool found = false;
    size_t len = strlen(key);
    while (fgets(line, sizeof(line), fp) != NULL) {
        if (strncmp(line, key, len) == 0 && line[len] == '=') {
            line[strcspn(line, "\r\n")] = '\0';
            int n = snprintf(out, cap, "%s", line + len + 1);
            found = n > 0 && (size_t)n < cap;
            break;
        }
    }
    fclose(fp);
    return found;
}

void yz_metamodule_detect(const char *sys_root, yz_device_info_t *info) {
    if (info == NULL) return;
    info->has_metamodule_env = false;
    info->mount_mode = YZ_MOUNT_NONE;
    info->metamodule_id[0] = '\0';
    info->metamodule_name[0] = '\0';
    /* The manager's selected link is authoritative. An installed module is not active proof. */
    char base[YZ_MAX_PATH], path[YZ_MAX_PATH + 32], value[32];
    yz_resolve_path(sys_root, "/data/adb/metamodule", base, sizeof(base));
    struct stat selected;
    bool active = lstat(base, &selected) == 0 && S_ISLNK(selected.st_mode) &&
                  stat(base, &selected) == 0 && S_ISDIR(selected.st_mode);
    (void)snprintf(path, sizeof(path), "%s/disable", base);
    active = active && access(path, F_OK) != 0;
    (void)snprintf(path, sizeof(path), "%s/remove", base);
    active = active && access(path, F_OK) != 0;
    (void)snprintf(path, sizeof(path), "%s/module.prop", base);
    active = active && read_key(path, "metamodule", value, sizeof(value)) &&
             (strcmp(value, "1") == 0 || strcmp(value, "true") == 0);
    if (active && read_key(path, "id", info->metamodule_id, sizeof(info->metamodule_id))) {
        (void)read_key(path, "name", info->metamodule_name, sizeof(info->metamodule_name));
        info->has_metamodule_env = true;
        /* Hook internals are delegated: names and available filesystems prove no backend. */
        info->mount_mode = YZ_MOUNT_METAMODULE_GENERIC;
    } else if (info->root_mgr == YZ_ROOT_MAGISK) {
        info->mount_mode = YZ_MOUNT_MAGISK_MAGIC;
    }
}

const char *yz_mount_mode_name(yz_mount_mode_t mode) {
    switch (mode) {
        case YZ_MOUNT_MAGISK_MAGIC: return "Magisk-MagicMount";
        case YZ_MOUNT_METAMODULE_GENERIC: return "Metamodule-delegated";
        default: return "None";
    }
}

static bool has_files(const char *path, unsigned depth) {
    if (depth > 8) return false;
    DIR *dir = opendir(path);
    if (dir == NULL) return false;
    bool found = false;
    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL && !found) {
        if (ent->d_name[0] == '.') continue;
        char child[YZ_MAX_PATH + 320];
        int n = snprintf(child, sizeof(child), "%s/%s", path, ent->d_name);
        struct stat st;
        if (n < 0 || (size_t)n >= sizeof(child) || lstat(child, &st) != 0) continue;
        found = (S_ISREG(st.st_mode) && st.st_size > 0) ||
                (S_ISDIR(st.st_mode) && has_files(child, depth + 1));
    }
    closedir(dir);
    return found;
}

yz_status_t yz_metamodule_prepare_stage(const yz_device_info_t *dev, const char *moddir) {
    if (dev == NULL || moddir == NULL || moddir[0] != '/' || strlen(moddir) >= YZ_MAX_PATH)
        return YZ_ERR_INVALID;
    if (dev->mount_mode == YZ_MOUNT_NONE ||
        ((dev->root_mgr == YZ_ROOT_KERNELSU || dev->root_mgr == YZ_ROOT_APATCH) &&
         !dev->has_metamodule_env)) return YZ_ERR_UNSUPPORTED;
    char tree[YZ_MAX_PATH + 32], flag[YZ_MAX_PATH + 32];
    (void)snprintf(tree, sizeof(tree), "%s/system", moddir);
    (void)snprintf(flag, sizeof(flag), "%s/skip_mount", moddir);
    if (has_files(tree, 0)) {
        return unlink(flag) == 0 || errno == ENOENT ? YZ_OK : YZ_ERR_IO;
    }
    FILE *fp = fopen(flag, "w");
    if (fp == NULL) return YZ_ERR_IO;
    return fclose(fp) == 0 ? YZ_OK : YZ_ERR_IO;
}
