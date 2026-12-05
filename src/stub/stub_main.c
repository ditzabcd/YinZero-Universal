#include "yinzero.h"

#include <stdio.h>
#include <string.h>

/*
 * Native C replacement executable stub (yinzero-stub).
 * Provides a valid ELF binary for optional non-critical vendor diagnostic tools
 * so init/shell invocations exit cleanly with status 0 without Exec format errors.
 */
int main(int argc, char **argv) {
    const char *prog = (argc > 0 && argv[0] != NULL) ? argv[0] : "yinzero-stub";
    const char *base = strrchr(prog, '/');
    base = (base != NULL) ? (base + 1) : prog;

    if (argc > 1 && argv[1] != NULL) {
        if (strcmp(argv[1], "--version") == 0 || strcmp(argv[1], "-v") == 0) {
            printf("%s (YinZero Universal Native Stub " YZ_VERSION_STR ")\n", base);
            return 0;
        }
        if (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0) {
            printf("Usage: %s [options] (managed by YinZero Universal)\n", base);
            return 0;
        }
    }

    return 0;
}
