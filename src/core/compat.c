#include "yinzero.h"

#include <errno.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

void yz_resolve_path(const char *sys_root, const char *abs_path, char *out, size_t cap) {
    if (out == NULL || cap == 0) {
        return;
    }
    if (abs_path == NULL) {
        out[0] = '\0';
        return;
    }
    int n = snprintf(out, cap, "%s%s", sys_root != NULL ? sys_root : "", abs_path);
    if (n < 0 || (size_t)n >= cap) out[0] = '\0';
}

bool yz_quiet_stdio(void) {
    bool ok = true;
    if (freopen("/dev/null", "r", stdin) == NULL) ok = false;
    if (freopen("/dev/null", "w", stdout) == NULL) ok = false;
    if (freopen("/dev/null", "w", stderr) == NULL) ok = false;
    return ok;
}

bool yz_run_quiet(char *const argv[]) {
    if (argv == NULL || argv[0] == NULL || access(argv[0], X_OK) != 0) return false;
    pid_t pid = fork();
    if (pid == 0) {
        if (!yz_quiet_stdio()) _exit(126);
        execv(argv[0], argv);
        _exit(127);
    }
    if (pid < 0) return false;
    int st = 0;
    pid_t result;
    do {
        result = waitpid(pid, &st, 0);
    } while (result < 0 && errno == EINTR);
    return result == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0;
}
