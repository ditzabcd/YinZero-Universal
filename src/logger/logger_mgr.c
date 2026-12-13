#include "yinzero.h"

#include <elf.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

extern int __system_property_set(const char *key, const char *value) __attribute__((weak));

bool yz_is_essential_runtime_binary(const char *name) {
    if (name == NULL || name[0] == '\0') return true;
    /* Only these optional command-line tools are eligible for an exit stub.
     * In particular logwrapper executes its arguments and logcat can be a daemon. */
    const char *tools[] = { "simpleperf" };
    for (size_t i = 0; i < sizeof(tools) / sizeof(tools[0]); i++) {
        if (strcmp(name, tools[i]) == 0) return false;
    }
    return true;
}

static bool valid_stub(const char *path) {
    unsigned char header[sizeof(Elf64_Ehdr)];
    FILE *fp = fopen(path, "rb");
    if (fp == NULL) return false;
    size_t n = fread(header, 1, sizeof(header), fp);
    fclose(fp);
    if (n < sizeof(Elf32_Ehdr) || memcmp(header, ELFMAG, SELFMAG) != 0 ||
        header[EI_DATA] != ELFDATA2LSB || header[EI_VERSION] != EV_CURRENT) return false;
    uint16_t machine = 0, type = 0;
    memcpy(&type, header + 16, sizeof(type));
    memcpy(&machine, header + 18, sizeof(machine));
#if defined(__aarch64__)
    const int arch = EM_AARCH64, cls = ELFCLASS64;
#elif defined(__arm__)
    const int arch = EM_ARM, cls = ELFCLASS32;
#elif defined(__x86_64__)
    const int arch = EM_X86_64, cls = ELFCLASS64;
#elif defined(__i386__)
    const int arch = EM_386, cls = ELFCLASS32;
#else
    return false;
#endif
#if defined(__aarch64__) || defined(__arm__) || defined(__x86_64__) || defined(__i386__)
    return machine == arch && header[EI_CLASS] == cls &&
           (cls != ELFCLASS64 || n == sizeof(Elf64_Ehdr)) && (type == ET_EXEC || type == ET_DYN);
#endif
}

static bool stage_stub(const char *source, const char *dest) {
    /* Never rewrite an existing inode: it may already be mounted or hardlinked. */
    char temp[YZ_MAX_PATH + 96];
    int n = snprintf(temp, sizeof(temp), "%s.XXXXXX", dest);
    if (n < 0 || (size_t)n >= sizeof(temp)) return false;
    int fd = mkstemp(temp);
    if (fd < 0) return false;
    FILE *out = fdopen(fd, "wb");
    if (out == NULL) {
        close(fd);
        (void)unlink(temp);
        return false;
    }
    FILE *in = fopen(source, "rb");
    bool ok = in != NULL;
    char buf[4096];
    size_t count;
    if (in != NULL) {
        while ((count = fread(buf, 1, sizeof(buf), in)) > 0) {
            if (fwrite(buf, 1, count, out) != count) { ok = false; break; }
        }
        if (ferror(in)) ok = false;
        fclose(in);
    }
    if (fflush(out) != 0 || fchmod(fd, 0755) != 0) ok = false;
    if (fclose(out) != 0) ok = false;
    if (ok && rename(temp, dest) == 0) return true;
    (void)unlink(temp);
    return false;
}

void yz_logger_stub_all_binaries(const yz_device_info_t *dev, const yz_config_t *cfg,
                                 const char *moddir, yz_apply_stats_t *stats) {
    if (dev == NULL || cfg == NULL || moddir == NULL || moddir[0] != '/' ||
        strlen(moddir) >= YZ_MAX_PATH || !cfg->enabled || !cfg->stub_binaries ||
        dev->mount_mode == YZ_MOUNT_NONE) return;
    char source[YZ_MAX_PATH + 64];
    (void)snprintf(source, sizeof(source), "%s/bin/yinzero-stub", moddir);
    if (!valid_stub(source)) return;
    const char *partitions[] = { "system", "vendor", "system_ext", "product", "odm" };
    const char *tools[] = { "simpleperf" };
    for (size_t p = 0; p < sizeof(partitions) / sizeof(partitions[0]); p++) {
        char dir[YZ_MAX_PATH + 64];
        (void)snprintf(dir, sizeof(dir), "%s/system", moddir);
        (void)mkdir(dir, 0755);
        if (p != 0) {
            (void)snprintf(dir, sizeof(dir), "%s/system/%s", moddir, partitions[p]);
            (void)mkdir(dir, 0755);
        }
        size_t len = strlen(dir);
        (void)snprintf(dir + len, sizeof(dir) - len, "/bin");
        for (size_t t = 0; t < sizeof(tools) / sizeof(tools[0]); t++) {
            char live[128], resolved[YZ_MAX_PATH], dest[YZ_MAX_PATH + 96];
            (void)snprintf(live, sizeof(live), "/%s/bin/%s", partitions[p], tools[t]);
            yz_resolve_path(dev->sys_root, live, resolved, sizeof(resolved));
            struct stat st;
            /* Do not mask multicall symlinks, directories, or unsupported files. */
            if (lstat(resolved, &st) != 0 || !S_ISREG(st.st_mode) || !(st.st_mode & 0111)) continue;
            (void)mkdir(dir, 0755);
            (void)snprintf(dest, sizeof(dest), "%s/%s", dir, tools[t]);
            if (stage_stub(source, dest) && stats != NULL) stats->binaries_stubbed++;
        }
    }
}

static void try_node(const yz_device_info_t *dev, const char *path, const char *value,
                     yz_apply_stats_t *stats) {
    bool ok = yz_sysfs_write_str(dev->sys_root, path, value);
    /* Count only values the kernel reports back, including denied/coerced writes. */
    if (ok) {
        char full[YZ_MAX_PATH], actual[64] = {0};
        yz_resolve_path(dev->sys_root, path, full, sizeof(full));
        FILE *fp = fopen(full, "r");
        ok = fp != NULL && fgets(actual, sizeof(actual), fp) != NULL;
        if (fp != NULL) fclose(fp);
        actual[strcspn(actual, "\r\n")] = '\0';
        if (strcmp(path, "/proc/sys/kernel/printk") == 0) {
            int a, b, c, d, e, f, g, h;
            ok = ok && sscanf(actual, "%d %d %d %d", &a, &b, &c, &d) == 4 &&
                 sscanf(value, "%d %d %d %d", &e, &f, &g, &h) == 4 &&
                 a == e && b == f && c == g && d == h;
        } else {
            ok = ok && strcmp(actual, value) == 0;
        }
    }
    if (stats != NULL) {
        if (ok) stats->sysfs_applied++;
        else stats->sysfs_skipped++;
    }
}

void yz_logger_apply_early(const yz_device_info_t *dev, const yz_config_t *cfg, yz_apply_stats_t *stats) {
    if (dev == NULL || cfg == NULL || !cfg->enabled) return;
    if (cfg->trim_kernel_printk && (dev->capabilities & YZ_CAP_SYSCTL_PRINTK)) {
        char level[32];
        int console_level = cfg->printk_level < 5 ? 5 : cfg->printk_level;
        (void)snprintf(level, sizeof(level), "%d 0 0 0", console_level);
        try_node(dev, "/proc/sys/kernel/printk", level, stats);
        try_node(dev, "/proc/sys/kernel/printk_devkmsg", "off", stats);
        try_node(dev, "/sys/module/printk/parameters/ignore_loglevel", "0", stats);
    }
    /* Crash dumps, tracing, Binder diagnostics, and vendor controls stay untouched. */
    /* system.prop is the sole property table, loaded by the manager; no fork per property. */
}

void yz_logger_apply_late(const yz_device_info_t *dev, const yz_config_t *cfg, yz_apply_stats_t *stats) {
    if (dev == NULL || cfg == NULL || !cfg->enabled) return;
    const char *keys[] = { "log.tag", "persist.log.tag" };
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
        char actual[16];
        bool ok = yz_prop_get(dev, keys[i], actual, sizeof(actual)) && strcmp(actual, "S") == 0;
        if (!ok && dev->sys_root[0] == '\0' && __system_property_set != NULL &&
            __system_property_set(keys[i], "S") == 0) {
            ok = yz_prop_get(dev, keys[i], actual, sizeof(actual)) && strcmp(actual, "S") == 0;
        }
        if (stats != NULL) {
            if (ok) stats->props_applied++;
            else stats->props_skipped++;
        }
    }
    /* Android init owns service lifecycle. Never kill arbitrary matching processes.
     * ctl.stop is asynchronous; report the request separately from verified state. */
    if (cfg->disable_logd && dev->sys_root[0] == '\0' && __system_property_set != NULL) {
        char state[32];
        if (yz_prop_get(dev, "init.svc.logd", state, sizeof(state)) &&
            (strcmp(state, "running") == 0 || strcmp(state, "restarting") == 0) &&
            __system_property_set("ctl.stop", "logd") == 0 && stats != NULL)
            stats->logd_stop_requested++;
    }
}
