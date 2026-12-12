#include "yinzero.h"

#include <elf.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

bool yz_is_essential_runtime_binary(const char *name) {
    if (name == NULL || name[0] == '\0') return true;
    /* Only these optional command-line tools are eligible for an exit stub.
     * In particular logwrapper executes its arguments and logcat can be a daemon. */
    const char *tools[] = { "atrace", "simpleperf", "bugreport", "bugreportz", "dmesg",
                            "logpersist.cat" };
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
    const char *tools[] = { "atrace", "simpleperf", "bugreport", "bugreportz", "dmesg", "logpersist.cat" };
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
    if (stats != NULL) {
        if (ok) stats->sysfs_applied++;
        else stats->sysfs_skipped++;
    }
}

void yz_logger_apply_early(const yz_device_info_t *dev, const yz_config_t *cfg, yz_apply_stats_t *stats) {
    if (dev == NULL || cfg == NULL || !cfg->enabled) return;
    if (cfg->trim_kernel_printk && (dev->capabilities & YZ_CAP_SYSCTL_PRINTK)) {
        char level[32];
        (void)snprintf(level, sizeof(level), "%d 0 0 0", cfg->printk_level);
        try_node(dev, "/proc/sys/kernel/printk", level, stats);
        try_node(dev, "/proc/sys/kernel/printk_devkmsg", "off", stats);
        try_node(dev, "/sys/module/printk/parameters/ignore_loglevel", "0", stats);
    }
    if (cfg->disable_ftrace && (dev->capabilities & YZ_CAP_FTRACE)) {
        try_node(dev, "/sys/kernel/tracing/tracing_on", "0", stats);
        try_node(dev, "/sys/kernel/debug/tracing/tracing_on", "0", stats);
    }
    if (cfg->disable_ramdumps && (dev->capabilities & YZ_CAP_RAMDUMPS)) {
        try_node(dev, "/sys/module/subsystem_restart/parameters/enable_ramdumps", "0", stats);
        try_node(dev, "/sys/module/ramoops/parameters/dump_oops", "0", stats);
    }
    /* Probe documented controls, never write to a diagnostic report or unknown node. */
    const char *nodes[] = {
        "/sys/module/binder/parameters/debug_mask",
        "/sys/module/binder_alloc/parameters/debug_mask",
        "/sys/module/drm/parameters/debug",
        "/sys/module/mtk_printk_ctrl/parameters/enable",
        "/sys/module/kgsl_3d0/parameters/log_level_cmd",
        "/sys/module/kgsl_3d0/parameters/log_level_ctxt",
        "/sys/module/kgsl_3d0/parameters/log_level_drv",
        "/sys/module/kgsl_3d0/parameters/log_level_mem",
        "/sys/module/kgsl_3d0/parameters/log_level_pwr"
    };
    for (size_t i = 0; i < sizeof(nodes) / sizeof(nodes[0]); i++) try_node(dev, nodes[i], "0", stats);
    /* system.prop is the sole property table, loaded by the manager; no fork per property. */
}

void yz_logger_apply_late(const yz_device_info_t *dev, const yz_config_t *cfg, yz_apply_stats_t *stats) {
    if (dev == NULL || cfg == NULL || !cfg->enabled || !cfg->aggressive_mode) return;
    const char *services[] = { "logd", "logcatd", "tombstoned", "debuggerd", "debuggerd64",
        "incidentd", "traced", "traced_probes", "traced_perf", "heapprofd", "profcollectd",
        "diag_mdlog", "cnss_diag", "mobile_log_d", "emdlogger1", "emdlogger2", "emdlogger3",
        "emdlogger4", "emdlogger5", "connsyslogger", "slogmodem", "ylog", "exynos_logd" };
    char stop[YZ_MAX_PATH];
    yz_resolve_path(dev->sys_root, "/system/bin/stop", stop, sizeof(stop));
    if (access(stop, X_OK) != 0) return;
    for (size_t i = 0; i < sizeof(services) / sizeof(services[0]); i++) {
        if (cfg->preserve_crash_logs && (strcmp(services[i], "tombstoned") == 0 ||
            strncmp(services[i], "debuggerd", 9) == 0)) continue;
        char prop[96], state[32];
        (void)snprintf(prop, sizeof(prop), "init.svc.%s", services[i]);
        if (!yz_prop_get(dev, prop, state, sizeof(state)) || strcmp(state, "running") != 0) continue;
        char *const args[] = { stop, (char *)services[i], NULL };
        if (yz_run_quiet(args) && stats != NULL) stats->services_stopped++;
    }
    /* init owns service lifetime: SIGKILL by comm could cause restart storms or PID races. */
}
