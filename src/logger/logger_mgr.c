#include "yinzero.h"

#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

/*
 * Only block self-overwriting YinZero or bootstrap binaries that would prevent
 * Android init/shell from executing YinZero itself.
 */
bool yz_is_essential_runtime_binary(const char *bin_name) {
    if (bin_name == NULL || bin_name[0] == '\0') {
        return true;
    }
    const char *keep_list[] = {
        "yinzerod",
        "yinzero-stub",
        "sh",
        "toybox",
        "toolbox",
        "linker",
        "linker64",
        "init",
        "app_process",
        "app_process32",
        "app_process64",
        "servicemanager",
        "hwservicemanager",
        "vndservicemanager",
        "zygote",
        "zygote64",
        "vold",
        "stop",
        "cmd",
        "appops"
    };
    for (size_t i = 0; i < sizeof(keep_list) / sizeof(keep_list[0]); i++) {
        if (strcmp(bin_name, keep_list[i]) == 0) {
            return true;
        }
    }
    return false;
}

static void mkdir_recursive_mode(const char *dir_path, mode_t mode) {
    char tmp[YZ_MAX_PATH + 160];
    (void)snprintf(tmp, sizeof(tmp), "%s", dir_path);
    for (char *p = tmp + 1; *p != '\0'; p++) {
        if (*p == '/') {
            *p = '\0';
            (void)mkdir(tmp, mode);
            *p = '/';
        }
    }
    (void)mkdir(tmp, mode);
}

static bool copy_elf_stub(const char *stub_src, const char *dst_path) {
    struct stat st_dst;
    if (stat(dst_path, &st_dst) == 0 && st_dst.st_size > 0) {
        return true;
    }

    FILE *in = fopen(stub_src, "rb");
    if (in == NULL) {
        return false;
    }
    FILE *out = fopen(dst_path, "wb");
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
    if (ok) {
        (void)chmod(dst_path, 0755);
    } else {
        (void)unlink(dst_path);
    }
    return ok;
}

void yz_logger_stub_all_binaries(const yz_device_info_t *dev, const yz_config_t *cfg,
                                  const char *moddir, yz_apply_stats_t *stats) {
    if (dev == NULL || cfg == NULL || moddir == NULL || moddir[0] == '\0') {
        return;
    }
    if (cfg->enabled == 0 || cfg->stub_binaries == 0) {
        return;
    }

    char stub_src[YZ_MAX_PATH + 64];
    (void)snprintf(stub_src, sizeof(stub_src), "%s/bin/yinzero-stub", moddir);
    struct stat st_stub;
    if (stat(stub_src, &st_stub) != 0 || st_stub.st_size <= 0) {
        yz_log_msg("WARN", "yinzero-stub ELF not found at %s; skipping binary stubbing", stub_src);
        return;
    }

    static const struct {
        const char *live_dir;
        const char *mod_overlay_dir;
    } scan_targets[] = {
        { "/system/bin",        "system/bin" },
        { "/vendor/bin",        "system/vendor/bin" },
        { "/system/vendor/bin", "system/vendor/bin" },
        { "/system_ext/bin",    "system/system_ext/bin" },
        { "/product/bin",       "system/product/bin" },
        { "/odm/bin",           "system/odm/bin" }
    };

    static const char *stub_targets[] = {
        /* Android core logging, crash, dump, trace & audit */
        "logd", "logcat", "logcatd", "logwrapper",
        "tombstoned", "crash_dump32", "crash_dump64",
        "debuggerd", "debuggerd64",
        "incidentd", "incident", "incident_helper",
        "statsd", "auditd",
        "dumpsys", "dumpstate", "bugreport", "bugreportz",
        "atrace", "perfetto", "traced", "traced_probes", "traced_perf",
        "simpleperf", "heapprofd", "profcollectd", "iprofd",
        "klogd", "syslogd", "dmesg",
        /* MediaTek, Qualcomm, Unisoc, Samsung, Xiaomi, Transsion loggers & diag */
        "mobile_log_d", "emdlogger1", "emdlogger2", "emdlogger3", "emdlogger5",
        "connsyslogger", "mtklog",
        "aee", "aee_aed", "aee_aed64", "aee_aedv", "aee_aedv64",
        "aee_core_forwarder", "aee_dumpstate", "aee_dumpstatev",
        "atcid", "atci_service", "meta_tst",
        "diag_mdlog", "diag_mdlog_system", "diag_callback_client",
        "diag_dci_sample", "diag_klog", "diag_qshrink4_daemon",
        "diag_socket_log", "diag_uart_log",
        "cnss_diag", "iwpriv", "pktlogconf", "tcpdump",
        "qseecom_sample_client", "subsystem_ramdump", "ramdump",
        "ssr_diag", "ssr_setup",
        "slogmodem", "ylog", "ylog_cli", "apr", "collect_apr",
        "log_service", "hwlogd", "imonitor", "dubaid", "hiview",
        "xlog", "mi_thermald_log", "mcd", "mqsasd", "tran_log", "tlogd"
    };

    char src_bin[YZ_MAX_PATH + 128];
    char dst_dir[YZ_MAX_PATH + 128];
    char dst_bin[YZ_MAX_PATH + 160];

    for (size_t d = 0; d < sizeof(scan_targets) / sizeof(scan_targets[0]); d++) {
        for (size_t b = 0; b < sizeof(stub_targets) / sizeof(stub_targets[0]); b++) {
            const char *name = stub_targets[b];
            if (yz_is_essential_runtime_binary(name)) {
                continue;
            }

            char abs_live[128];
            (void)snprintf(abs_live, sizeof(abs_live), "%s/%s", scan_targets[d].live_dir, name);
            yz_resolve_path(dev->sys_root, abs_live, src_bin, sizeof(src_bin));

            struct stat st_live;
            if (lstat(src_bin, &st_live) != 0) {
                continue;
            }

            (void)snprintf(dst_dir, sizeof(dst_dir), "%s/%s", moddir, scan_targets[d].mod_overlay_dir);
            mkdir_recursive_mode(dst_dir, 0755);

            (void)snprintf(dst_bin, sizeof(dst_bin), "%s/%s", dst_dir, name);
            if (copy_elf_stub(stub_src, dst_bin)) {
                if (stats != NULL) {
                    stats->binaries_stubbed++;
                }
            }
        }
    }
}

static void try_write_node(const yz_device_info_t *dev, const char *abs_path,
                           const char *val, yz_apply_stats_t *stats) {
    if (yz_sysfs_write_str(dev->sys_root, abs_path, val)) {
        if (stats != NULL) stats->sysfs_applied++;
    } else {
        if (stats != NULL) stats->sysfs_skipped++;
    }
}

static void try_set_prop(const yz_device_info_t *dev, const char *key,
                         const char *val, yz_apply_stats_t *stats) {
    if (yz_prop_set(dev, key, val)) {
        if (stats != NULL) stats->props_applied++;
    } else {
        if (stats != NULL) stats->props_skipped++;
    }
}

static bool stop_service_by_name(const yz_device_info_t *dev, const char *svc, yz_apply_stats_t *stats) {
    char stop_bin[YZ_MAX_PATH];
    yz_resolve_path(dev->sys_root, "/system/bin/stop", stop_bin, sizeof(stop_bin));
    if (access(stop_bin, X_OK) != 0) {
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
        execl(stop_bin, "stop", svc, (char *)NULL);
        _exit(127);
    }
    if (pid < 0) {
        return false;
    }
    int st = 0;
    (void)waitpid(pid, &st, 0);
    if (WIFEXITED(st) && WEXITSTATUS(st) == 0) {
        if (stats != NULL) stats->services_stopped++;
        return true;
    }
    return false;
}

static bool is_kill_target_comm(const char *comm) {
    if (comm == NULL || comm[0] == '\0' || yz_is_essential_runtime_binary(comm)) {
        return false;
    }
    const char *targets[] = {
        "logd", "logcat", "logcatd",
        "tombstoned", "crash_dump32", "crash_dump64",
        "debuggerd", "debuggerd64",
        "incidentd", "statsd", "auditd",
        "perfetto", "traced", "traced_probes", "traced_perf",
        "heapprofd", "profcollectd",
        "mobile_log_d", "emdlogger1", "emdlogger2", "emdlogger3", "emdlogger5",
        "connsyslogger", "mtklog",
        "aee_aed", "aee_aed64", "aee_aedv", "aee_aedv64",
        "diag_mdlog", "cnss_diag", "tcpdump",
        "slogmodem", "ylog", "hiview", "mqsasd", "tran_log", "tlogd"
    };
    for (size_t i = 0; i < sizeof(targets) / sizeof(targets[0]); i++) {
        if (strcmp(comm, targets[i]) == 0) {
            return true;
        }
    }
    return false;
}

static void kill_surviving_loggers_procfs(const yz_device_info_t *dev, yz_apply_stats_t *stats) {
    if (dev->sys_root[0] != '\0') {
        /* Never send real SIGKILL during isolated mock sysroot tests */
        return;
    }

    DIR *d = opendir("/proc");
    if (d == NULL) {
        return;
    }

    pid_t self_pid = getpid();
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (!isdigit((unsigned char)ent->d_name[0])) {
            continue;
        }
        pid_t pid = (pid_t)strtol(ent->d_name, NULL, 10);
        if (pid <= 2 || pid == self_pid) {
            continue;
        }

        char comm_path[64];
        (void)snprintf(comm_path, sizeof(comm_path), "/proc/%d/comm", (int)pid);
        FILE *fp = fopen(comm_path, "r");
        if (fp == NULL) {
            continue;
        }
        char comm[64] = {0};
        if (fgets(comm, sizeof(comm), fp) != NULL) {
            comm[strcspn(comm, "\r\n")] = '\0';
        }
        fclose(fp);

        if (is_kill_target_comm(comm)) {
            if (kill(pid, SIGKILL) == 0 && stats != NULL) {
                stats->processes_killed++;
            }
        }
    }
    closedir(d);
}

void yz_logger_apply_early(const yz_device_info_t *dev, const yz_config_t *cfg, yz_apply_stats_t *stats) {
    if (dev == NULL || cfg == NULL || cfg->enabled == 0) {
        return;
    }

    /* 1. Silence kernel console & devkmsg completely */
    if (cfg->trim_kernel_printk && (dev->capabilities & YZ_CAP_SYSCTL_PRINTK) != 0) {
        char printk_val[32];
        int lvl = (cfg->printk_level >= 0 && cfg->printk_level <= 7) ? cfg->printk_level : 0;
        (void)snprintf(printk_val, sizeof(printk_val), "%d 0 0 0", lvl);
        try_write_node(dev, "/proc/sys/kernel/printk", printk_val, stats);
        try_write_node(dev, "/proc/sys/kernel/printk_devkmsg", "off", stats);
        try_write_node(dev, "/proc/sys/kernel/printk_ratelimit", "0", stats);
        try_write_node(dev, "/proc/sys/kernel/printk_ratelimit_burst", "0", stats);
        try_write_node(dev, "/sys/module/printk/parameters/ignore_loglevel", "0", stats);
        try_write_node(dev, "/sys/module/printk/parameters/console_suspend", "1", stats);
    }

    /* 2. Disable ftrace & tracing buffers */
    if (cfg->disable_ftrace) {
        try_write_node(dev, "/sys/kernel/tracing/tracing_on", "0", stats);
        try_write_node(dev, "/sys/kernel/debug/tracing/tracing_on", "0", stats);
        try_write_node(dev, "/sys/kernel/tracing/buffer_size_kb", "1", stats);
    }

    /* 3. Disable ramdumps, ramoops, and SELinux audit kernel noise */
    if (cfg->disable_ramdumps) {
        try_write_node(dev, "/sys/module/subsystem_restart/parameters/enable_ramdumps", "0", stats);
        try_write_node(dev, "/sys/module/ramoops/parameters/dump_oops", "0", stats);
        try_write_node(dev, "/sys/fs/selinux/log", "0", stats);
    }

    /* 4. Silence all known binder, driver, touch, MediaTek, Qualcomm debug sysfs/proc nodes */
    const char *debug_nodes[] = {
        "/dev/binderfs/binder_logs/transaction_log",
        "/dev/binderfs/binder_logs/failed_transaction_log",
        "/proc/debugdriver/driverdump",
        "/sys/block/zram0/debug_stat",
        "/proc/scsi/sg/debug",
        "/sys/module/fts_ts/parameters/debug_log",
        "/sys/module/fts_ts/parameters/fts_debug",
        "/proc/mtk_printk_ctrl",
        "/sys/module/mtk_printk_ctrl/parameters/enable",
        "/sys/module/ccci/parameters/md_log_level",
        "/sys/module/mtk_disp/parameters/debug",
        "/sys/module/mtk_drm/parameters/debug",
        "/sys/module/kgsl_3d0/parameters/log_level_cmd",
        "/sys/module/kgsl_3d0/parameters/log_level_ctxt",
        "/sys/module/kgsl_3d0/parameters/log_level_drv",
        "/sys/module/kgsl_3d0/parameters/log_level_mem",
        "/sys/module/kgsl_3d0/parameters/log_level_pwr"
    };
    for (size_t i = 0; i < sizeof(debug_nodes) / sizeof(debug_nodes[0]); i++) {
        try_write_node(dev, debug_nodes[i], "0", stats);
    }

    /* 5. Aggressive system properties: disable logd, tombstones, audit, tracing, and vendor logs */
    const struct {
        const char *k;
        const char *v;
    } agg_props[] = {
        { "logd.disable", "1" },
        { "persist.logd.disable", "1" },
        { "ro.logd.size", "0" },
        { "ro.logd.size.crash", "0" },
        { "persist.logd.size", "0" },
        { "persist.logd.size.debug", "0" },
        { "persist.logd.size.verbose", "0" },
        { "persist.logd.size.crash", "0" },
        { "tombstoned.max_tombstone_count", "0" },
        { "tombstoned.max_anr_count", "0" },
        { "persist.sys.tombstones", "0" },
        { "persist.sys.disable.tombstones", "1" },
        { "ro.audit.log", "0" },
        { "persist.sys.audit", "0" },
        { "persist.sys.audit_log", "0" },
        { "persist.sys.disable_rescue", "true" },
        { "persist.traced.enable", "0" },
        { "persist.traced_perf.enable", "0" },
        { "debug.hwui.level", "0" },
        { "debug.egl.profiler", "0" },
        { "debug.hwc.otf", "0" },
        { "debug.hwc_dump_en", "0" },
        { "debug.sf.dump", "0" },
        { "debug.sf.ddms", "0" },
        { "debug.mdpcomp.logs", "0" },
        { "debug.sensors.diag_buffer_log", "false" },
        { "persist.wpa_supplicant.debug", "0" },
        { "vendor.bluetooth.startbtlogger", "false" },
        { "persist.vendor.service.bdroid.snooplog", "0" },
        { "persist.vendor.service.bdroid.soclog", "0" },
        { "persist.camera.debug.logfile", "0" },
        { "persist.camera.iface.logs", "0" },
        { "persist.camera.isp.debug", "0" },
        { "persist.camera.mct.debug", "0" },
        { "persist.camera.sensor.debug", "0" },
        { "persist.mtk.log.enable", "0" },
        { "persist.vendor.mtk.log.enable", "0" },
        { "persist.mtk.wcn.log", "0" },
        { "persist.mtk.connsys.log", "0" },
        { "persist.mtk.met.log", "0" },
        { "persist.vendor.mtk.md.log", "0" },
        { "persist.mtk.gps.log", "0" },
        { "persist.vendor.sys.modem.diag.mdlog", "false" },
        { "persist.vendor.radio.adb_log_on", "0" },
        { "persist.vendor.net.logmask", "0" },
        { "persist.sys.apr.enabled", "0" },
        { "persist.vendor.slog.enabled", "0" }
    };

    for (size_t i = 0; i < sizeof(agg_props) / sizeof(agg_props[0]); i++) {
        try_set_prop(dev, agg_props[i].k, agg_props[i].v, stats);
    }
}

void yz_logger_apply_late(const yz_device_info_t *dev, const yz_config_t *cfg, yz_apply_stats_t *stats) {
    if (dev == NULL || cfg == NULL || cfg->enabled == 0) {
        return;
    }

    const char *all_log_services[] = {
        "logd", "logcatd", "tombstoned",
        "crash_dump32", "crash_dump64",
        "debuggerd", "debuggerd64",
        "incidentd", "statsd", "auditd",
        "traced", "traced_probes", "perfetto",
        "tcpdump", "cnss_diag",
        "diag_mdlog", "diag_mdlog_start",
        "mobile_log_d", "emdlogger1", "emdlogger2",
        "emdlogger3", "emdlogger5", "connsyslogger",
        "mtklog", "aee_aed", "aee_aed64",
        "aee_aedv", "aee_aedv64",
        "slogmodem", "ylog", "hiview", "mqsasd"
    };

    for (size_t i = 0; i < sizeof(all_log_services) / sizeof(all_log_services[0]); i++) {
        (void)stop_service_by_name(dev, all_log_services[i], stats);
    }

    kill_surviving_loggers_procfs(dev, stats);
}
