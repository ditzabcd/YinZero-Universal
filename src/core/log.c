#include "yinzero.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#define YZ_LOG_MAX_BYTES (256 * 1024)

static FILE *g_log_fp = NULL;
static bool g_to_stderr = false;
static char g_log_file[YZ_MAX_PATH] = {0};

void yz_resolve_path(const char *sys_root, const char *abs_path, char *out, size_t cap) {
    if (out == NULL || cap == 0) {
        return;
    }
    if (abs_path == NULL) {
        out[0] = '\0';
        return;
    }
    if (sys_root != NULL && sys_root[0] != '\0') {
        (void)snprintf(out, cap, "%s%s", sys_root, abs_path);
    } else {
        (void)snprintf(out, cap, "%s", abs_path);
    }
}

static void rotate_if_needed(const char *path) {
    struct stat st;
    if (path == NULL || path[0] == '\0') {
        return;
    }
    if (stat(path, &st) == 0 && st.st_size >= YZ_LOG_MAX_BYTES) {
        char old_path[YZ_MAX_PATH + 8];
        (void)snprintf(old_path, sizeof(old_path), "%s.old", path);
        (void)rename(path, old_path);
    }
}

void yz_log_init(const char *log_path, bool to_stderr) {
    g_to_stderr = to_stderr;
    if (g_log_fp != NULL) {
        fclose(g_log_fp);
        g_log_fp = NULL;
    }
    if (log_path != NULL && log_path[0] != '\0') {
        (void)snprintf(g_log_file, sizeof(g_log_file), "%s", log_path);
        rotate_if_needed(g_log_file);
        g_log_fp = fopen(g_log_file, "a");
        if (g_log_fp != NULL) {
            setvbuf(g_log_fp, NULL, _IOLBF, 0);
        }
    }
}

void yz_log_msg(const char *level, const char *fmt, ...) {
    char ts[32] = "0000-00-00 00:00:00";
    time_t now = time(NULL);
    struct tm tm_buf;
    if (localtime_r(&now, &tm_buf) != NULL) {
        (void)strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm_buf);
    }

    char msg[1024];
    va_list ap;
    va_start(ap, fmt);
    (void)vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    const char *lvl = (level != NULL) ? level : "INFO";
    if (g_log_fp != NULL) {
        fprintf(g_log_fp, "[%s] [%s] %s\n", ts, lvl, msg);
    }
    if (g_to_stderr) {
        fprintf(stderr, "[%s] [%s] %s\n", ts, lvl, msg);
    }
}

void yz_log_close(void) {
    if (g_log_fp != NULL) {
        fclose(g_log_fp);
        g_log_fp = NULL;
    }
}
