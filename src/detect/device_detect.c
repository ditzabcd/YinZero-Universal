#include "yinzero.h"

#include <ctype.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>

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

static bool read_prop_via_exec(const char *bin_path, const char *key, char *out, size_t cap) {
    if (access(bin_path, X_OK) != 0) {
        return false;
    }
    int pipefd[2];
    if (pipe(pipefd) != 0) {
        return false;
    }
    pid_t pid = fork();
    if (pid == 0) {
        close(pipefd[0]);
        (void)dup2(pipefd[1], STDOUT_FILENO);
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            (void)dup2(devnull, STDERR_FILENO);
            close(devnull);
        }
        close(pipefd[1]);
        execl(bin_path, bin_path, key, (char *)NULL);
        _exit(127);
    }
    close(pipefd[1]);
    if (pid < 0) {
        close(pipefd[0]);
        return false;
    }
    char buf[256] = {0};
    ssize_t n = read(pipefd[0], buf, sizeof(buf) - 1);
    close(pipefd[0]);
    int st = 0;
    (void)waitpid(pid, &st, 0);
    if (n > 0) {
        buf[strcspn(buf, "\r\n")] = '\0';
        if (buf[0] != '\0') {
            (void)snprintf(out, cap, "%s", buf);
            return true;
        }
    }
    return false;
}

static void get_sysprop_universal(const yz_device_info_t *dev, const char *key, char *out, size_t cap) {
    out[0] = '\0';
    const char *root = (dev != NULL) ? dev->sys_root : "";

    const char *prop_files[] = {
        "/system/build.prop",
        "/vendor/build.prop",
        "/product/build.prop",
        "/odm/build.prop"
    };
    for (size_t i = 0; i < sizeof(prop_files) / sizeof(prop_files[0]); i++) {
        char full[YZ_MAX_PATH];
        yz_resolve_path(root, prop_files[i], full, sizeof(full));
        if (read_prop_from_file(full, key, out, cap)) {
            return;
        }
    }

    if (root[0] == '\0') {
        if (dev != NULL && dev->resetprop_bin[0] != '\0') {
            if (read_prop_via_exec(dev->resetprop_bin, key, out, cap)) {
                return;
            }
        }
        if (read_prop_via_exec("/system/bin/getprop", key, out, cap)) {
            return;
        }
    }
}

static void detect_resetprop_and_root(yz_device_info_t *info) {
    const char *root = info->sys_root;
    const char *rp_candidates[] = {
        "/data/adb/magisk/magisk",
        "/data/adb/ksu/bin/resetprop",
        "/data/adb/ap/bin/resetprop",
        "/system/bin/resetprop",
        "/sbin/resetprop"
    };

    if (path_exists_rel(root, "/data/adb/ksu", F_OK) ||
        path_exists_rel(root, "/data/adb/ksud", F_OK) ||
        getenv("KSU") != NULL) {
        info->root_mgr = YZ_ROOT_KERNELSU;
    } else if (path_exists_rel(root, "/data/adb/ap", F_OK) ||
               path_exists_rel(root, "/data/adb/apd", F_OK) ||
               getenv("APATCH") != NULL) {
        info->root_mgr = YZ_ROOT_APATCH;
    } else if (path_exists_rel(root, "/data/adb/magisk", F_OK) ||
               getenv("MAGISK_VER") != NULL) {
        info->root_mgr = YZ_ROOT_MAGISK;
    } else {
        info->root_mgr = YZ_ROOT_NONE;
    }

    for (size_t i = 0; i < sizeof(rp_candidates) / sizeof(rp_candidates[0]); i++) {
        char full[YZ_MAX_PATH];
        yz_resolve_path(root, rp_candidates[i], full, sizeof(full));
        if (access(full, X_OK) == 0) {
            (void)snprintf(info->resetprop_bin, sizeof(info->resetprop_bin), "%s", full);
            info->capabilities |= YZ_CAP_RESETPROP;
            break;
        }
    }
}

static yz_soc_vendor_t classify_soc(const char *platform, const char *hw, const char *soc_mfg) {
    const char *fields[3] = { platform, hw, soc_mfg };
    for (size_t i = 0; i < 3; i++) {
        const char *s = fields[i];
        if (s == NULL || s[0] == '\0') {
            continue;
        }
        if (str_contains_ci(s, "qcom") || str_contains_ci(s, "qualcomm") ||
            str_contains_ci(s, "msm") || str_contains_ci(s, "sdm") ||
            strncmp(s, "sm", 2) == 0 || str_contains_ci(s, "bengal") ||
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

    detect_resetprop_and_root(info);
    yz_metamodule_detect(info->sys_root, info);

    char sdk_buf[32] = {0};
    get_sysprop_universal(info, "ro.build.version.sdk", sdk_buf, sizeof(sdk_buf));
    info->sdk_version = (sdk_buf[0] != '\0') ? (int)strtol(sdk_buf, NULL, 10) : 0;

    get_sysprop_universal(info, "ro.build.version.release",
                          info->android_release, sizeof(info->android_release));
    if (info->android_release[0] == '\0') {
        (void)snprintf(info->android_release, sizeof(info->android_release), "unknown");
    }

    char hw[64] = {0};
    char soc_mfg[64] = {0};
    get_sysprop_universal(info, "ro.board.platform", info->soc_platform, sizeof(info->soc_platform));
    get_sysprop_universal(info, "ro.hardware", hw, sizeof(hw));
    get_sysprop_universal(info, "ro.soc.manufacturer", soc_mfg, sizeof(soc_mfg));
    get_sysprop_universal(info, "ro.product.manufacturer", info->manufacturer, sizeof(info->manufacturer));
    get_sysprop_universal(info, "ro.product.brand", info->brand, sizeof(info->brand));

    info->soc_vendor = classify_soc(info->soc_platform, hw, soc_mfg);
    if (info->soc_platform[0] == '\0' && hw[0] != '\0') {
        (void)snprintf(info->soc_platform, sizeof(info->soc_platform), "%s", hw);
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
    if (path_exists_rel(info->sys_root, "/dev/binderfs/binder_logs/transaction_log", W_OK)) {
        info->capabilities |= YZ_CAP_BINDER_LOGS;
    }
    if (path_exists_rel(info->sys_root, "/system/bin/cmd", X_OK) ||
        path_exists_rel(info->sys_root, "/system/bin/appops", X_OK)) {
        info->capabilities |= YZ_CAP_APPOPS;
    }
    if (path_exists_rel(info->sys_root, "/sys/class/wakeup", F_OK) ||
        path_exists_rel(info->sys_root, "/sys/kernel/debug/wakeup_sources", R_OK)) {
        info->capabilities |= YZ_CAP_WAKEUP_SYSFS;
    }

    char sel_path[YZ_MAX_PATH];
    yz_resolve_path(info->sys_root, "/sys/fs/selinux/enforce", sel_path, sizeof(sel_path));
    FILE *sfp = fopen(sel_path, "r");
    if (sfp != NULL) {
        int ch = fgetc(sfp);
        if (ch == '1') {
            info->capabilities |= YZ_CAP_SELINUX_ENFORCE;
        }
        fclose(sfp);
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

bool yz_prop_set(const yz_device_info_t *dev, const char *key, const char *val) {
    if (dev == NULL || key == NULL || val == NULL) {
        return false;
    }
    if (yz_is_protected_property(key)) {
        return false;
    }
    if ((dev->capabilities & YZ_CAP_RESETPROP) == 0 || dev->resetprop_bin[0] == '\0') {
        return false;
    }
    pid_t pid = fork();
    if (pid == 0) {
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            (void)dup2(devnull, STDOUT_FILENO);
            (void)dup2(devnull, STDERR_FILENO);
            close(devnull);
        }
        if (strstr(dev->resetprop_bin, "magisk") != NULL) {
            execl(dev->resetprop_bin, "resetprop", "-n", key, val, (char *)NULL);
        } else {
            execl(dev->resetprop_bin, dev->resetprop_bin, "-n", key, val, (char *)NULL);
        }
        _exit(127);
    }
    if (pid < 0) {
        return false;
    }
    int st = 0;
    if (waitpid(pid, &st, 0) < 0) {
        return false;
    }
    return WIFEXITED(st) && WEXITSTATUS(st) == 0;
}
