#include "yinzero.h"

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

bool yz_is_protected_service(const char *svc_name) {
    if (svc_name == NULL || svc_name[0] == '\0') {
        return true;
    }
    const char *protected_list[] = {
        "logd",
        "logcatd",
        "tombstoned",
        "crash_dump32",
        "crash_dump64",
        "debuggerd",
        "debuggerd64",
        "incidentd",
        "statsd",
        "auditd",
        "vold",
        "zygote",
        "zygote64",
        "surfaceflinger",
        "servicemanager",
        "hwservicemanager",
        "vndservicemanager",
        "thermal-engine",
        "thermalserviced"
    };
    for (size_t i = 0; i < sizeof(protected_list) / sizeof(protected_list[0]); i++) {
        if (strcmp(svc_name, protected_list[i]) == 0) {
            return true;
        }
    }
    return false;
}

bool yz_is_protected_property(const char *prop_name) {
    if (prop_name == NULL || prop_name[0] == '\0') {
        return true;
    }
    const char *blocked_props[] = {
        "logd.disable",
        "persist.logd.disable",
        "ro.logd.size",
        "ro.logd.size.crash",
        "persist.sys.tombstones",
        "persist.sys.disable.tombstones",
        "persist.sys.tombstoned",
        "tombstoned.max_tombstone_count",
        "tombstoned.max_anr_count",
        "persist.sys.audit",
        "persist.sys.audit_log",
        "ro.audit.log",
        "persist.sys.disable_rescue",
        "persist.sys.oom_crash_on_watchdog"
    };
    for (size_t i = 0; i < sizeof(blocked_props) / sizeof(blocked_props[0]); i++) {
        if (strcmp(prop_name, blocked_props[i]) == 0) {
            return true;
        }
    }
    return false;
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

static bool stop_service_safely(const yz_device_info_t *dev, const char *svc, yz_apply_stats_t *stats) {
    if (yz_is_protected_service(svc)) {
        if (stats != NULL) stats->services_protected++;
        return false;
    }

    char stop_bin[YZ_MAX_PATH];
    char rc1[YZ_MAX_PATH];
    char rc2[YZ_MAX_PATH];
    char init_prop[128];

    yz_resolve_path(dev->sys_root, "/system/bin/stop", stop_bin, sizeof(stop_bin));
    (void)snprintf(init_prop, sizeof(init_prop), "/system/etc/init/%s.rc", svc);
    yz_resolve_path(dev->sys_root, init_prop, rc1, sizeof(rc1));
    (void)snprintf(init_prop, sizeof(init_prop), "/vendor/etc/init/%s.rc", svc);
    yz_resolve_path(dev->sys_root, init_prop, rc2, sizeof(rc2));

    if (access(stop_bin, X_OK) != 0 || (access(rc1, F_OK) != 0 && access(rc2, F_OK) != 0)) {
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

void yz_logger_apply_early(const yz_device_info_t *dev, const yz_config_t *cfg, yz_apply_stats_t *stats) {
    if (dev == NULL || cfg == NULL || cfg->enabled == 0) {
        return;
    }

    /* 1. Trim kernel console verbosity while keeping EMERG/ALERT/CRIT/ERR/WARN intact */
    if (cfg->trim_kernel_printk && (dev->capabilities & YZ_CAP_SYSCTL_PRINTK) != 0) {
        char printk_val[32];
        int lvl = (cfg->printk_level >= 1 && cfg->printk_level <= 7) ? cfg->printk_level : 4;
        (void)snprintf(printk_val, sizeof(printk_val), "%d 4 1 7", lvl);
        try_write_node(dev, "/proc/sys/kernel/printk", printk_val, stats);
        try_write_node(dev, "/proc/sys/kernel/printk_devkmsg", "ratelimit", stats);
        try_write_node(dev, "/proc/sys/kernel/printk_ratelimit", "5", stats);
        try_write_node(dev, "/proc/sys/kernel/printk_ratelimit_burst", "10", stats);
        try_write_node(dev, "/sys/module/printk/parameters/ignore_loglevel", "0", stats);
        try_write_node(dev, "/sys/module/printk/parameters/console_suspend", "1", stats);
    }

    /* 2. Disable ftrace overhead when supported */
    if (cfg->disable_ftrace && (dev->capabilities & YZ_CAP_FTRACE) != 0) {
        try_write_node(dev, "/sys/kernel/tracing/tracing_on", "0", stats);
        try_write_node(dev, "/sys/kernel/debug/tracing/tracing_on", "0", stats);
    }

    /* 3. Disable heavy ramdump partitions while keeping userland crash/tombstone diagnostics */
    if (cfg->disable_ramdumps && (dev->capabilities & YZ_CAP_RAMDUMPS) != 0) {
        try_write_node(dev, "/sys/module/subsystem_restart/parameters/enable_ramdumps", "0", stats);
        try_write_node(dev, "/sys/module/ramoops/parameters/dump_oops", "0", stats);
    }

    /* 4. Capability-probed optional driver debug nodes */
    if (cfg->reduce_verbose_logs) {
        const char *optional_debug_nodes[] = {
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
            "/sys/module/mtk_drm/parameters/debug"
        };
        for (size_t i = 0; i < sizeof(optional_debug_nodes) / sizeof(optional_debug_nodes[0]); i++) {
            try_write_node(dev, optional_debug_nodes[i], "0", stats);
        }

        /* 5. Compatible logd ring buffer tuning: curb debug/verbose bloat, keep crash ring intact */
        try_set_prop(dev, "persist.logd.size.debug", "64K", stats);
        try_set_prop(dev, "persist.logd.size.verbose", "64K", stats);
        if (cfg->preserve_crash_logs) {
            try_set_prop(dev, "persist.logd.size.crash", "256K", stats);
        }
        try_set_prop(dev, "persist.traced.enable", "0", stats);
        try_set_prop(dev, "persist.traced_perf.enable", "0", stats);
        try_set_prop(dev, "debug.hwui.level", "0", stats);
        try_set_prop(dev, "debug.egl.profiler", "0", stats);
        try_set_prop(dev, "debug.hwc.otf", "0", stats);
        try_set_prop(dev, "debug.hwc_dump_en", "0", stats);
        try_set_prop(dev, "debug.sf.dump", "0", stats);
        try_set_prop(dev, "debug.sf.ddms", "0", stats);
        try_set_prop(dev, "debug.mdpcomp.logs", "0", stats);
        try_set_prop(dev, "debug.sensors.diag_buffer_log", "false", stats);
        try_set_prop(dev, "persist.wpa_supplicant.debug", "0", stats);
        try_set_prop(dev, "vendor.bluetooth.startbtlogger", "false", stats);
        try_set_prop(dev, "persist.vendor.service.bdroid.snooplog", "0", stats);
        try_set_prop(dev, "persist.vendor.service.bdroid.soclog", "0", stats);
        try_set_prop(dev, "persist.camera.debug.logfile", "0", stats);
        try_set_prop(dev, "persist.camera.iface.logs", "0", stats);
        try_set_prop(dev, "persist.camera.isp.debug", "0", stats);
        try_set_prop(dev, "persist.camera.mct.debug", "0", stats);
        try_set_prop(dev, "persist.camera.sensor.debug", "0", stats);
    }

    /* 6. Vendor-scoped verbose diagnostic suppression based on detected SoC */
    if (cfg->disable_vendor_diag) {
        if (dev->soc_vendor == YZ_SOC_MEDIATEK) {
            try_set_prop(dev, "persist.mtk.log.enable", "0", stats);
            try_set_prop(dev, "persist.vendor.mtk.log.enable", "0", stats);
            try_set_prop(dev, "persist.mtk.wcn.log", "0", stats);
            try_set_prop(dev, "persist.mtk.connsys.log", "0", stats);
            try_set_prop(dev, "persist.mtk.met.log", "0", stats);
            try_set_prop(dev, "persist.vendor.mtk.md.log", "0", stats);
            try_set_prop(dev, "persist.mtk.gps.log", "0", stats);
        } else if (dev->soc_vendor == YZ_SOC_QUALCOMM) {
            try_set_prop(dev, "persist.vendor.sys.modem.diag.mdlog", "false", stats);
            try_set_prop(dev, "persist.vendor.radio.adb_log_on", "0", stats);
            try_set_prop(dev, "persist.vendor.net.logmask", "0", stats);
        } else if (dev->soc_vendor == YZ_SOC_UNISOC) {
            try_set_prop(dev, "persist.sys.apr.enabled", "0", stats);
            try_set_prop(dev, "persist.vendor.slog.enabled", "0", stats);
        }
    }
}

void yz_logger_apply_late(const yz_device_info_t *dev, const yz_config_t *cfg, yz_apply_stats_t *stats) {
    if (dev == NULL || cfg == NULL || cfg->enabled == 0 || cfg->disable_vendor_diag == 0) {
        return;
    }

    const char *optional_diag_services[] = {
        "tcpdump",
        "cnss_diag",
        "diag_mdlog",
        "diag_mdlog_start",
        "mobile_log_d",
        "emdlogger1",
        "emdlogger2",
        "emdlogger3",
        "emdlogger5",
        "connsyslogger",
        "mtklog",
        "slogmodem",
        "ylog"
    };

    for (size_t i = 0; i < sizeof(optional_diag_services) / sizeof(optional_diag_services[0]); i++) {
        (void)stop_service_safely(dev, optional_diag_services[i], stats);
    }
}
