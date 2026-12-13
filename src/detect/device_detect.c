#include "yinzero.h"

#include <ctype.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/utsname.h>
#include <unistd.h>

/* Optional bionic interface: unresolved on a host or unusual libc => file fallback. */
extern int __system_property_get(const char *key, char *value) __attribute__((weak));

static bool str_contains_ci(const char *haystack, const char *needle) {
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
static bool path_exists_rel(const char *sys_root, const char *abs_path, int mode) {
    char full[YZ_MAX_PATH];
    yz_resolve_path(sys_root, abs_path, full, sizeof(full));
    return access(full, mode) == 0;
}

static bool read_prop_from_file(const char *file_path, const char *key, char *out, size_t cap) {
    FILE *fp = fopen(file_path, "r");
    if (fp == NULL) {
        return false;
    }
    size_t klen = strlen(key);
    char line[512];
    bool found = false;
    while (fgets(line, sizeof(line), fp) != NULL) {
        if (line[0] == '#' || line[0] == '\n') {
            continue;
        }
        if (strncmp(line, key, klen) == 0 && line[klen] == '=') {
            char *val = line + klen + 1;
            size_t l = strcspn(val, "\r\n");
            val[l] = '\0';
            (void)snprintf(out, cap, "%s", val);
            found = true;
            break;
        }
    }
    fclose(fp);
    return found;
}

bool yz_prop_get(const yz_device_info_t *dev, const char *key, char *out, size_t cap) {
    if (key == NULL || out == NULL || cap == 0) return false;
    out[0] = '\0';
    const char *root = (dev != NULL) ? dev->sys_root : "";
    if (root[0] == '\0' && __system_property_get != NULL) {
        /* Android's property ABI specifies PROP_VALUE_MAX = 92, including NUL. */
        char value[92] = {0};
        if (__system_property_get(key, value) > 0) {
            (void)snprintf(out, cap, "%s", value);
            return true;
        }
    }

    const char *prop_files[] = {
        "/system/build.prop",
        "/system/system/build.prop",
        "/default.prop",
        "/vendor/build.prop",
        "/product/build.prop",
        "/odm/build.prop"
    };
    for (size_t i = 0; i < sizeof(prop_files) / sizeof(prop_files[0]); i++) {
        char full[YZ_MAX_PATH];
        yz_resolve_path(root, prop_files[i], full, sizeof(full));
        if (read_prop_from_file(full, key, out, cap)) {
            return true;
        }
    }

    return false;
}

static void detect_root_manager(yz_device_info_t *info) {
    const char *root = info->sys_root;
    if (path_exists_rel(root, "/data/adb/ksu", F_OK) ||
        path_exists_rel(root, "/data/adb/ksud", F_OK) ||
        (root[0] == '\0' && getenv("KSU") != NULL && strcmp(getenv("KSU"), "true") == 0)) {
        info->root_mgr = YZ_ROOT_KERNELSU;
    } else if (path_exists_rel(root, "/data/adb/ap", F_OK) ||
               path_exists_rel(root, "/data/adb/apd", F_OK) ||
               (root[0] == '\0' && getenv("APATCH") != NULL && strcmp(getenv("APATCH"), "true") == 0)) {
        info->root_mgr = YZ_ROOT_APATCH;
    } else if (path_exists_rel(root, "/data/adb/magisk", F_OK) ||
               (root[0] == '\0' && getenv("MAGISK_VER") != NULL)) {
        info->root_mgr = YZ_ROOT_MAGISK;
    } else {
        info->root_mgr = YZ_ROOT_NONE;
    }

}

static yz_soc_vendor_t classify_soc(const char *platform, const char *hw, const char *soc_mfg,
                                    const char *soc_model) {
    const char *fields[4] = { platform, hw, soc_mfg, soc_model };
    for (size_t i = 0; i < 4; i++) {
        const char *s = fields[i];
        if (s == NULL || s[0] == '\0') {
            continue;
        }
        if (str_contains_ci(s, "qcom") || str_contains_ci(s, "qualcomm") ||
            str_contains_ci(s, "msm") || str_contains_ci(s, "sdm") ||
            (s[1] != '\0' && tolower((unsigned char)s[0]) == 's' &&
             tolower((unsigned char)s[1]) == 'm' && isdigit((unsigned char)s[2])) ||
            str_contains_ci(s, "bengal") ||
            str_contains_ci(s, "lahaina") || str_contains_ci(s, "taro") ||
            str_contains_ci(s, "kalama") || str_contains_ci(s, "pineapple")) {
            return YZ_SOC_QUALCOMM;
        }
        if (str_contains_ci(s, "mt6") || str_contains_ci(s, "mt8") ||
            str_contains_ci(s, "mediatek") || str_contains_ci(s, "helio") ||
            str_contains_ci(s, "dimensity")) {
            return YZ_SOC_MEDIATEK;
        }
        if (str_contains_ci(s, "exynos") || str_contains_ci(s, "s5e") ||
            str_contains_ci(s, "universal")) {
            return YZ_SOC_EXYNOS;
        }
        if (str_contains_ci(s, "unisoc") || str_contains_ci(s, "spreadtrum") ||
            str_contains_ci(s, "ums") || str_contains_ci(s, "sc98")) {
            return YZ_SOC_UNISOC;
        }
        if (str_contains_ci(s, "tensor") || str_contains_ci(s, "gs101") ||
            str_contains_ci(s, "gs201") || str_contains_ci(s, "zuma")) {
            return YZ_SOC_TENSOR;
        }
        if (str_contains_ci(s, "kirin") || str_contains_ci(s, "hisilicon")) {
            return YZ_SOC_KIRIN;
        }
    }
    return YZ_SOC_GENERIC;
}

void yz_detect_device(const char *sys_root, yz_device_info_t *info) {
    if (info == NULL) {
        return;
    }
    memset(info, 0, sizeof(*info));
    if (sys_root != NULL && sys_root[0] != '\0') {
        (void)snprintf(info->sys_root, sizeof(info->sys_root), "%s", sys_root);
    }

    struct utsname uts;
    memset(&uts, 0, sizeof(uts));
    if (uname(&uts) == 0) {
        (void)snprintf(info->kernel_release, sizeof(info->kernel_release), "%s", uts.release);
        (void)sscanf(uts.release, "%d.%d.%d",
                     &info->kernel_major, &info->kernel_minor, &info->kernel_patch);
    }

#if defined(__aarch64__)
    (void)snprintf(info->arch, sizeof(info->arch), "arm64-v8a");
#elif defined(__arm__)
    (void)snprintf(info->arch, sizeof(info->arch), "armeabi-v7a");
#elif defined(__x86_64__)
    (void)snprintf(info->arch, sizeof(info->arch), "x86_64");
#elif defined(__i386__)
    (void)snprintf(info->arch, sizeof(info->arch), "x86");
#else
    (void)snprintf(info->arch, sizeof(info->arch), "%s", uts.machine);
#endif

    detect_root_manager(info);
    yz_metamodule_detect(info->sys_root, info);

    char sdk_buf[32] = {0};
    (void)yz_prop_get(info, "ro.build.version.sdk", sdk_buf, sizeof(sdk_buf));
    info->sdk_version = (sdk_buf[0] != '\0') ? (int)strtol(sdk_buf, NULL, 10) : 0;

    (void)yz_prop_get(info, "ro.build.version.release",
                          info->android_release, sizeof(info->android_release));
    if (info->android_release[0] == '\0') {
        (void)snprintf(info->android_release, sizeof(info->android_release), "unknown");
    }

    char hw[64] = {0};
    char soc_mfg[64] = {0};
    (void)yz_prop_get(info, "ro.board.platform", info->soc_platform, sizeof(info->soc_platform));
    if (info->soc_platform[0] == '\0')
        (void)yz_prop_get(info, "ro.mediatek.platform", info->soc_platform, sizeof(info->soc_platform));
    (void)yz_prop_get(info, "ro.hardware", hw, sizeof(hw));
    (void)yz_prop_get(info, "ro.soc.manufacturer", soc_mfg, sizeof(soc_mfg));
    (void)yz_prop_get(info, "ro.soc.model", info->soc_model, sizeof(info->soc_model));
    (void)yz_prop_get(info, "ro.product.manufacturer", info->manufacturer, sizeof(info->manufacturer));
    (void)yz_prop_get(info, "ro.product.brand", info->brand, sizeof(info->brand));
    if (info->brand[0] == '\0')
        (void)yz_prop_get(info, "ro.product.vendor.brand", info->brand, sizeof(info->brand));
    (void)yz_prop_get(info, "ro.product.model", info->model, sizeof(info->model));
    if (info->model[0] == '\0')
        (void)yz_prop_get(info, "ro.product.vendor.model", info->model, sizeof(info->model));
    (void)yz_prop_get(info, "ro.product.device", info->device, sizeof(info->device));

    info->soc_vendor = classify_soc(info->soc_platform, hw, soc_mfg, info->soc_model);
    if (info->soc_platform[0] == '\0' && hw[0] != '\0') {
        (void)snprintf(info->soc_platform, sizeof(info->soc_platform), "%s", hw);
    }
    if (info->soc_platform[0] == '\0' && info->soc_model[0] != '\0') {
        (void)snprintf(info->soc_platform, sizeof(info->soc_platform), "%s", info->soc_model);
    }

    if (path_exists_rel(info->sys_root, "/proc/sys/kernel/printk", W_OK)) {
        info->capabilities |= YZ_CAP_SYSCTL_PRINTK;
    }
    if (path_exists_rel(info->sys_root, "/sys/kernel/tracing/tracing_on", W_OK) ||
        path_exists_rel(info->sys_root, "/sys/kernel/debug/tracing/tracing_on", W_OK)) {
        info->capabilities |= YZ_CAP_FTRACE;
    }
    if (path_exists_rel(info->sys_root, "/sys/module/subsystem_restart/parameters/enable_ramdumps", W_OK) ||
        path_exists_rel(info->sys_root, "/sys/module/ramoops/parameters/dump_oops", W_OK)) {
        info->capabilities |= YZ_CAP_RAMDUMPS;
    }
    if (path_exists_rel(info->sys_root, "/system/bin/cmd", X_OK) ||
        path_exists_rel(info->sys_root, "/system/bin/appops", X_OK)) {
        info->capabilities |= YZ_CAP_APPOPS;
    }
    if (path_exists_rel(info->sys_root, "/sys/class/wakeup", F_OK) ||
        path_exists_rel(info->sys_root, "/sys/kernel/debug/wakeup_sources", R_OK)) {
        info->capabilities |= YZ_CAP_WAKEUP_SYSFS;
    }
}

const char *yz_soc_vendor_name(yz_soc_vendor_t vendor) {
    switch (vendor) {
        case YZ_SOC_QUALCOMM: return "Qualcomm";
        case YZ_SOC_MEDIATEK: return "MediaTek";
        case YZ_SOC_EXYNOS:   return "Exynos";
        case YZ_SOC_UNISOC:   return "Unisoc";
        case YZ_SOC_TENSOR:   return "Google Tensor";
        case YZ_SOC_KIRIN:    return "HiSilicon Kirin";
        default:              return "Generic/AOSP";
    }
}

const char *yz_root_mgr_name(yz_root_mgr_t mgr) {
    switch (mgr) {
        case YZ_ROOT_MAGISK:   return "Magisk";
        case YZ_ROOT_KERNELSU: return "KernelSU";
        case YZ_ROOT_APATCH:   return "APatch";
        default:               return "None/Shell";
    }
}

bool yz_sysfs_write_str(const char *sys_root, const char *abs_path, const char *val) {
    if (abs_path == NULL || val == NULL) {
        return false;
    }
    char full[YZ_MAX_PATH];
    yz_resolve_path(sys_root, abs_path, full, sizeof(full));
    if (access(full, W_OK) != 0) {
        return false;
    }
    int fd = open(full, O_WRONLY | O_CLOEXEC);
    if (fd < 0) {
        return false;
    }
    size_t len = strlen(val);
    ssize_t w = write(fd, val, len);
    close(fd);
    return (w == (ssize_t)len);
}
