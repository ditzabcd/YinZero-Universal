#include "yinzero.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void yz_config_set_defaults(yz_config_t *cfg) {
    if (cfg == NULL) {
        return;
    }
    memset(cfg, 0, sizeof(*cfg));
    cfg->enabled = 1;
    cfg->aggressive_mode = 1;
    cfg->stub_binaries = 1;
    cfg->reduce_verbose_logs = 1;
    cfg->preserve_crash_logs = 0;
    cfg->trim_kernel_printk = 1;
    cfg->printk_level = 0;
    cfg->disable_ftrace = 1;
    cfg->disable_vendor_diag = 1;
    cfg->disable_ramdumps = 1;
    cfg->wakelock_opt = 1;
    cfg->wakelock_threshold_ms = 5000;
    cfg->clean_stale_logs = 1;
    cfg->font_override = 1;
    cfg->boot_stabilize_sec = 5;
}

yz_status_t yz_config_validate(const yz_config_t *cfg) {
    if (cfg == NULL) {
        return YZ_ERR_INVALID;
    }
    if (cfg->enabled < 0 || cfg->enabled > 1) return YZ_ERR_INVALID;
    if (cfg->aggressive_mode < 0 || cfg->aggressive_mode > 1) return YZ_ERR_INVALID;
    if (cfg->stub_binaries < 0 || cfg->stub_binaries > 1) return YZ_ERR_INVALID;
    if (cfg->reduce_verbose_logs < 0 || cfg->reduce_verbose_logs > 1) return YZ_ERR_INVALID;
    if (cfg->preserve_crash_logs < 0 || cfg->preserve_crash_logs > 1) return YZ_ERR_INVALID;
    if (cfg->trim_kernel_printk < 0 || cfg->trim_kernel_printk > 1) return YZ_ERR_INVALID;
    if (cfg->printk_level < 0 || cfg->printk_level > 7) return YZ_ERR_INVALID;
    if (cfg->disable_ftrace < 0 || cfg->disable_ftrace > 1) return YZ_ERR_INVALID;
    if (cfg->disable_vendor_diag < 0 || cfg->disable_vendor_diag > 1) return YZ_ERR_INVALID;
    if (cfg->disable_ramdumps < 0 || cfg->disable_ramdumps > 1) return YZ_ERR_INVALID;
    if (cfg->wakelock_opt < 0 || cfg->wakelock_opt > 1) return YZ_ERR_INVALID;
    if (cfg->wakelock_threshold_ms < 1000 || cfg->wakelock_threshold_ms > 3600000) return YZ_ERR_INVALID;
    if (cfg->clean_stale_logs < 0 || cfg->clean_stale_logs > 1) return YZ_ERR_INVALID;
    if (cfg->font_override < 0 || cfg->font_override > 1) return YZ_ERR_INVALID;
    if (cfg->boot_stabilize_sec < 1 || cfg->boot_stabilize_sec > 60) return YZ_ERR_INVALID;
    return YZ_OK;
}

static char *trim_ws(char *s) {
    while (*s != '\0' && isspace((unsigned char)*s)) {
        s++;
    }
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) {
        s[--len] = '\0';
    }
    return s;
}

static bool parse_int_strict(const char *val, int *out) {
    if (val == NULL || *val == '\0' || out == NULL) {
        return false;
    }
    char *end = NULL;
    long v = strtol(val, &end, 10);
    if (end == val || *end != '\0') {
        return false;
    }
    *out = (int)v;
    return true;
}

static yz_status_t parse_config_file(const char *path, yz_config_t *out_cfg) {
    if (path == NULL || out_cfg == NULL) {
        return YZ_ERR_INVALID;
    }
    FILE *fp = fopen(path, "r");
    if (fp == NULL) {
        return YZ_ERR_IO;
    }

    yz_config_t tmp;
    yz_config_set_defaults(&tmp);

    char line[256];
    bool valid_syntax = true;
    while (fgets(line, sizeof(line), fp) != NULL) {
        char *p = trim_ws(line);
        if (*p == '\0' || *p == '#') {
            continue;
        }
        char *eq = strchr(p, '=');
        if (eq == NULL) {
            valid_syntax = false;
            break;
        }
        *eq = '\0';
        char *key = trim_ws(p);
        char *val = trim_ws(eq + 1);
        int iv = 0;
        if (!parse_int_strict(val, &iv)) {
            valid_syntax = false;
            break;
        }

        if (strcmp(key, "enabled") == 0) tmp.enabled = iv;
        else if (strcmp(key, "aggressive_mode") == 0) tmp.aggressive_mode = iv;
        else if (strcmp(key, "stub_binaries") == 0) tmp.stub_binaries = iv;
        else if (strcmp(key, "reduce_verbose_logs") == 0) tmp.reduce_verbose_logs = iv;
        else if (strcmp(key, "preserve_crash_logs") == 0) tmp.preserve_crash_logs = iv;
        else if (strcmp(key, "trim_kernel_printk") == 0) tmp.trim_kernel_printk = iv;
        else if (strcmp(key, "printk_level") == 0) tmp.printk_level = iv;
        else if (strcmp(key, "disable_ftrace") == 0) tmp.disable_ftrace = iv;
        else if (strcmp(key, "disable_vendor_diag") == 0) tmp.disable_vendor_diag = iv;
        else if (strcmp(key, "disable_ramdumps") == 0) tmp.disable_ramdumps = iv;
        else if (strcmp(key, "wakelock_opt") == 0) tmp.wakelock_opt = iv;
        else if (strcmp(key, "wakelock_threshold_ms") == 0) tmp.wakelock_threshold_ms = iv;
        else if (strcmp(key, "clean_stale_logs") == 0) tmp.clean_stale_logs = iv;
        else if (strcmp(key, "font_override") == 0) tmp.font_override = iv;
        else if (strcmp(key, "boot_stabilize_sec") == 0) tmp.boot_stabilize_sec = iv;
    }
    fclose(fp);

    if (!valid_syntax || yz_config_validate(&tmp) != YZ_OK) {
        return YZ_ERR_INVALID;
    }
    *out_cfg = tmp;
    return YZ_OK;
}

yz_status_t yz_config_save_atomic(const char *path, const yz_config_t *cfg) {
    if (path == NULL || cfg == NULL) {
        return YZ_ERR_INVALID;
    }
    if (yz_config_validate(cfg) != YZ_OK) {
        return YZ_ERR_INVALID;
    }

    char tmp_path[YZ_MAX_PATH + 8];
    (void)snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);

    FILE *fp = fopen(tmp_path, "w");
    if (fp == NULL) {
        return YZ_ERR_IO;
    }

    fprintf(fp,
            "# YinZero Universal Aggressive Configuration (" YZ_VERSION_STR ")\n"
            "enabled=%d\n"
            "aggressive_mode=%d\n"
            "stub_binaries=%d\n"
            "reduce_verbose_logs=%d\n"
            "preserve_crash_logs=%d\n"
            "trim_kernel_printk=%d\n"
            "printk_level=%d\n"
            "disable_ftrace=%d\n"
            "disable_vendor_diag=%d\n"
            "disable_ramdumps=%d\n"
            "wakelock_opt=%d\n"
            "wakelock_threshold_ms=%d\n"
            "clean_stale_logs=%d\n"
            "font_override=%d\n"
            "boot_stabilize_sec=%d\n",
            cfg->enabled,
            cfg->aggressive_mode,
            cfg->stub_binaries,
            cfg->reduce_verbose_logs,
            cfg->preserve_crash_logs,
            cfg->trim_kernel_printk,
            cfg->printk_level,
            cfg->disable_ftrace,
            cfg->disable_vendor_diag,
            cfg->disable_ramdumps,
            cfg->wakelock_opt,
            cfg->wakelock_threshold_ms,
            cfg->clean_stale_logs,
            cfg->font_override,
            cfg->boot_stabilize_sec);

    if (fflush(fp) != 0) {
        fclose(fp);
        (void)unlink(tmp_path);
        return YZ_ERR_IO;
    }
    (void)fsync(fileno(fp));
    fclose(fp);

    if (rename(tmp_path, path) != 0) {
        (void)unlink(tmp_path);
        return YZ_ERR_IO;
    }
    return YZ_OK;
}

yz_status_t yz_config_load_with_recovery(const char *path, const char *bak_path, yz_config_t *out_cfg) {
    if (path == NULL || out_cfg == NULL) {
        return YZ_ERR_INVALID;
    }

    if (parse_config_file(path, out_cfg) == YZ_OK) {
        if (bak_path != NULL && bak_path[0] != '\0') {
            (void)yz_config_save_atomic(bak_path, out_cfg);
        }
        return YZ_OK;
    }

    if (bak_path != NULL && parse_config_file(bak_path, out_cfg) == YZ_OK) {
        yz_log_msg("WARN", "Primary config invalid; recovered from backup %s", bak_path);
        (void)yz_config_save_atomic(path, out_cfg);
        return YZ_OK;
    }

    yz_config_set_defaults(out_cfg);
    (void)yz_config_save_atomic(path, out_cfg);
    if (bak_path != NULL && bak_path[0] != '\0') {
        (void)yz_config_save_atomic(bak_path, out_cfg);
    }
    return YZ_OK;
}

yz_status_t yz_config_restore_backup(const char *path, const char *bak_path) {
    yz_config_t cfg;
    if (parse_config_file(bak_path, &cfg) != YZ_OK) {
        yz_config_set_defaults(&cfg);
    }
    return yz_config_save_atomic(path, &cfg);
}

static bool read_kernel_boot_id(const char *sys_root, char *buf, size_t cap) {
    if (buf == NULL || cap == 0) {
        return false;
    }
    char path[YZ_MAX_PATH];
    yz_resolve_path(sys_root, "/proc/sys/kernel/random/boot_id", path, sizeof(path));
    FILE *fp = fopen(path, "r");
    if (fp == NULL) {
        return false;
    }
    bool ok = false;
    if (fgets(buf, (int)cap, fp) != NULL) {
        size_t l = strcspn(buf, "\r\n");
        buf[l] = '\0';
        ok = (l > 0);
    }
    fclose(fp);
    return ok;
}

bool yz_boot_guard_check_and_arm(const char *sys_root, const char *guard_path, const char *moddir) {
    if (guard_path == NULL || guard_path[0] == '\0') {
        return true;
    }

    char cur_id[128] = {0};
    if (!read_kernel_boot_id(sys_root, cur_id, sizeof(cur_id))) {
        return true;
    }

    FILE *fp = fopen(guard_path, "r");
    if (fp != NULL) {
        char prev_id[128] = {0};
        if (fgets(prev_id, sizeof(prev_id), fp) != NULL) {
            prev_id[strcspn(prev_id, "\r\n")] = '\0';
        }
        fclose(fp);

        if (prev_id[0] != '\0' && strcmp(prev_id, cur_id) != 0) {
            yz_log_msg("ERROR", "Incomplete previous boot detected (prev=%s cur=%s); auto-disabling module",
                       prev_id, cur_id);
            if (moddir != NULL && moddir[0] != '\0') {
                char disable_path[YZ_MAX_PATH + 16];
                (void)snprintf(disable_path, sizeof(disable_path), "%s/disable", moddir);
                FILE *dfp = fopen(disable_path, "w");
                if (dfp != NULL) {
                    fclose(dfp);
                }
            }
            (void)unlink(guard_path);
            return false;
        }
    }

    fp = fopen(guard_path, "w");
    if (fp != NULL) {
        fprintf(fp, "%s\n", cur_id);
        fclose(fp);
    }
    return true;
}

void yz_boot_guard_disarm(const char *guard_path) {
    if (guard_path != NULL && guard_path[0] != '\0') {
        (void)unlink(guard_path);
    }
}
