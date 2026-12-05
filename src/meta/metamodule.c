#include "yinzero.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static bool contains_ci(const char *haystack, const char *needle) {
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

static bool read_prop_key(const char *prop_file, const char *key, char *out, size_t cap) {
    FILE *fp = fopen(prop_file, "r");
    if (fp == NULL) {
        return false;
    }
    size_t klen = strlen(key);
    char line[512];
    bool found = false;
    while (fgets(line, sizeof(line), fp) != NULL) {
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') {
            continue;
        }
        if (strncmp(line, key, klen) == 0 && line[klen] == '=') {
            char *v = line + klen + 1;
            v[strcspn(v, "\r\n")] = '\0';
            (void)snprintf(out, cap, "%s", v);
            found = true;
            break;
        }
    }
    fclose(fp);
    return found;
}

static bool kernel_has_filesystem(const char *sys_root, const char *fs_name) {
    char fs_path[YZ_MAX_PATH];
    yz_resolve_path(sys_root, "/proc/filesystems", fs_path, sizeof(fs_path));
    FILE *fp = fopen(fs_path, "r");
    if (fp == NULL) {
        return false;
    }
    char line[256];
    bool supported = false;
    while (fgets(line, sizeof(line), fp) != NULL) {
        if (strstr(line, fs_name) != NULL) {
            supported = true;
            break;
        }
    }
    fclose(fp);
    return supported;
}

static bool inspect_metamodule_dir(const char *mod_dir,
                                   char *out_id, size_t id_cap,
                                   char *out_name, size_t name_cap,
                                   char *out_desc, size_t desc_cap,
                                   bool require_flag) {
    char prop_path[YZ_MAX_PATH + 320];
    char dis_path[YZ_MAX_PATH + 320];
    char rem_path[YZ_MAX_PATH + 320];

    (void)snprintf(prop_path, sizeof(prop_path), "%s/module.prop", mod_dir);
    (void)snprintf(dis_path, sizeof(dis_path), "%s/disable", mod_dir);
    (void)snprintf(rem_path, sizeof(rem_path), "%s/remove", mod_dir);

    struct stat st;
    if (stat(prop_path, &st) != 0 || st.st_size <= 0) {
        return false;
    }
    if (access(dis_path, F_OK) == 0 || access(rem_path, F_OK) == 0) {
        return false;
    }

    if (require_flag) {
        char meta_val[32] = {0};
        if (!read_prop_key(prop_path, "metamodule", meta_val, sizeof(meta_val))) {
            return false;
        }
        if (strcmp(meta_val, "1") != 0 && !contains_ci(meta_val, "true")) {
            return false;
        }
    }

    out_id[0] = '\0';
    out_name[0] = '\0';
    out_desc[0] = '\0';
    (void)read_prop_key(prop_path, "id", out_id, id_cap);
    (void)read_prop_key(prop_path, "name", out_name, name_cap);
    (void)read_prop_key(prop_path, "description", out_desc, desc_cap);

    if (out_id[0] == '\0') {
        (void)snprintf(out_id, id_cap, "metamodule");
    }
    if (out_name[0] == '\0') {
        (void)snprintf(out_name, name_cap, "%s", out_id);
    }
    return true;
}

static yz_mount_mode_t classify_metamodule_backend(const char *sys_root,
                                                   const char *id,
                                                   const char *name,
                                                   const char *desc) {
    char susfs_dir[YZ_MAX_PATH];
    yz_resolve_path(sys_root, "/sys/fs/susfs", susfs_dir, sizeof(susfs_dir));

    if (contains_ci(id, "vfs") || contains_ci(name, "vfs") || contains_ci(desc, "vfs") ||
        contains_ci(id, "susfs") || contains_ci(name, "susfs") || access(susfs_dir, F_OK) == 0) {
        return YZ_MOUNT_METAMODULE_VFS;
    }
    if (contains_ci(id, "magic") || contains_ci(name, "magic") || contains_ci(desc, "magic")) {
        return YZ_MOUNT_METAMODULE_MAGIC;
    }
    if (contains_ci(id, "bind") || contains_ci(name, "bind") || contains_ci(desc, "bind")) {
        return YZ_MOUNT_METAMODULE_BIND;
    }
    if (contains_ci(id, "overlay") || contains_ci(name, "overlay") || contains_ci(desc, "overlay") ||
        kernel_has_filesystem(sys_root, "overlay")) {
        return YZ_MOUNT_METAMODULE_OVERLAY;
    }
    return YZ_MOUNT_METAMODULE_BIND;
}

void yz_metamodule_detect(const char *sys_root, yz_device_info_t *info) {
    if (info == NULL) {
        return;
    }

    char meta_link[YZ_MAX_PATH];
    char modules_dir[YZ_MAX_PATH];
    char desc_buf[256] = {0};

    yz_resolve_path(sys_root, "/data/adb/metamodule", meta_link, sizeof(meta_link));
    yz_resolve_path(sys_root, "/data/adb/modules", modules_dir, sizeof(modules_dir));

    bool found = inspect_metamodule_dir(meta_link,
                                        info->metamodule_id, sizeof(info->metamodule_id),
                                        info->metamodule_name, sizeof(info->metamodule_name),
                                        desc_buf, sizeof(desc_buf),
                                        false);

    if (!found) {
        DIR *d = opendir(modules_dir);
        if (d != NULL) {
            struct dirent *ent;
            char candidate[YZ_MAX_PATH + 280];
            while ((ent = readdir(d)) != NULL) {
                if (ent->d_name[0] == '.') {
                    continue;
                }
                (void)snprintf(candidate, sizeof(candidate), "%s/%s", modules_dir, ent->d_name);
                if (inspect_metamodule_dir(candidate,
                                           info->metamodule_id, sizeof(info->metamodule_id),
                                           info->metamodule_name, sizeof(info->metamodule_name),
                                           desc_buf, sizeof(desc_buf),
                                           true)) {
                    found = true;
                    break;
                }
            }
            closedir(d);
        }
    }

    if (found) {
        info->has_metamodule_env = true;
        info->mount_mode = classify_metamodule_backend(sys_root,
                                                       info->metamodule_id,
                                                       info->metamodule_name,
                                                       desc_buf);
        return;
    }

    info->has_metamodule_env = false;
    if (info->root_mgr == YZ_ROOT_MAGISK) {
        info->mount_mode = YZ_MOUNT_MAGISK_MAGIC;
        (void)snprintf(info->metamodule_id, sizeof(info->metamodule_id), "magisk-builtin");
        (void)snprintf(info->metamodule_name, sizeof(info->metamodule_name), "Magisk Built-in Magic Mount");
    } else {
        info->mount_mode = YZ_MOUNT_NONE;
        (void)snprintf(info->metamodule_id, sizeof(info->metamodule_id), "none");
        (void)snprintf(info->metamodule_name, sizeof(info->metamodule_name), "None (Missing/Empty)");
    }
}

const char *yz_mount_mode_name(yz_mount_mode_t mode) {
    switch (mode) {
        case YZ_MOUNT_MAGISK_MAGIC:       return "Magisk-MagicMount";
        case YZ_MOUNT_METAMODULE_OVERLAY: return "Metamodule-OverlayFS";
        case YZ_MOUNT_METAMODULE_MAGIC:   return "Metamodule-MagicMount";
        case YZ_MOUNT_METAMODULE_VFS:     return "Metamodule-VFS";
        case YZ_MOUNT_METAMODULE_BIND:    return "Metamodule-BindMount";
        default:                          return "None";
    }
}

static bool dir_has_regular_files(const char *dir_path) {
    DIR *d = opendir(dir_path);
    if (d == NULL) {
        return false;
    }
    struct dirent *ent;
    bool has_files = false;
    char child[YZ_MAX_PATH + 280];
    while ((ent = readdir(d)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        (void)snprintf(child, sizeof(child), "%s/%s", dir_path, ent->d_name);
        struct stat st;
        if (stat(child, &st) == 0) {
            if (S_ISREG(st.st_mode) && st.st_size > 0) {
                has_files = true;
                break;
            }
            if (S_ISDIR(st.st_mode) && dir_has_regular_files(child)) {
                has_files = true;
                break;
            }
        }
    }
    closedir(d);
    return has_files;
}

yz_status_t yz_metamodule_prepare_stage(const yz_device_info_t *dev, const char *moddir) {
    if (dev == NULL || moddir == NULL || moddir[0] == '\0') {
        return YZ_ERR_INVALID;
    }

    bool requires_external_meta = (dev->root_mgr == YZ_ROOT_KERNELSU || dev->root_mgr == YZ_ROOT_APATCH);
    if (requires_external_meta && !dev->has_metamodule_env) {
        yz_log_msg("ERROR", "Metamodule kosong atau tidak terpasang pada %s; instalasi dibatalkan.",
                   yz_root_mgr_name(dev->root_mgr));
        return YZ_ERR_UNSUPPORTED;
    }

    if (dev->mount_mode == YZ_MOUNT_NONE) {
        yz_log_msg("ERROR", "Tidak ada metode mount (OverlayFS/MagicMount/VFS) yang tersedia; instalasi dibatalkan.");
        return YZ_ERR_UNSUPPORTED;
    }

    char sys_tree[YZ_MAX_PATH + 32];
    char skip_flag[YZ_MAX_PATH + 32];
    (void)snprintf(sys_tree, sizeof(sys_tree), "%s/system", moddir);
    (void)snprintf(skip_flag, sizeof(skip_flag), "%s/skip_mount", moddir);

    if (dir_has_regular_files(sys_tree)) {
        (void)unlink(skip_flag);
    } else {
        FILE *fp = fopen(skip_flag, "w");
        if (fp != NULL) {
            fclose(fp);
        }
    }

    yz_log_msg("INFO", "Metamodule terdeteksi: id=%s, name=%s, mode=%s",
               dev->metamodule_id, dev->metamodule_name, yz_mount_mode_name(dev->mount_mode));
    return YZ_OK;
}
