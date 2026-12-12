#include "yinzero.h"

#include <ctype.h>
#include <string.h>

static bool contains_token_ci(const char *haystack, const char *needle) {
    if (haystack == NULL || needle == NULL || *needle == '\0') return false;
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p != '\0'; p++) {
        size_t i = 0;
        while (i < nlen && p[i] != '\0' &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) i++;
        if (i == nlen) return true;
    }
    return false;
}

bool yz_is_essential_system_package(const char *pkg) {
    if (pkg == NULL || pkg[0] == '\0') return true;
    if (strcmp(pkg, "android") == 0 ||
        strcmp(pkg, "com.android.systemui") == 0 ||
        strcmp(pkg, "com.android.settings") == 0 ||
        strcmp(pkg, "com.android.phone") == 0 ||
        strcmp(pkg, "com.android.providers.telephony") == 0 ||
        strcmp(pkg, "com.android.deskclock") == 0 ||
        strcmp(pkg, "com.google.android.deskclock") == 0) return true;
    return contains_token_ci(pkg, "magisk") || contains_token_ci(pkg, "kernelsu") ||
           contains_token_ci(pkg, "apatch");
}

void yz_wakelock_optimize(const yz_device_info_t *dev, const yz_config_t *cfg,
                          yz_apply_stats_t *stats) {
    /* Legacy setting retained for config compatibility; never deny wake locks. */
    (void)dev;
    (void)cfg;
    (void)stats;
}

void yz_wakelock_restore_all(const yz_device_info_t *dev) {
    /* Previous AppOps values cannot be reconstructed safely during removal. */
    (void)dev;
}
