#ifndef YINZERO_H
#define YINZERO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define YZ_VERSION_STR   "v8.0.1"
#define YZ_VERSION_CODE  81

#define YZ_DATA_DIR      "/data/adb/yinzero"
#define YZ_CONF_PATH     "/data/adb/yinzero/yinzero.conf"
#define YZ_CONF_BAK_PATH "/data/adb/yinzero/yinzero.conf.bak"
#define YZ_LOG_PATH      "/data/adb/yinzero/yinzero.log"
#define YZ_GUARD_PATH    "/data/adb/yinzero/.boot_guard"

#define YZ_MAX_PATH      512

typedef enum {
    YZ_OK = 0,
    YZ_ERR_INVALID = -1,
    YZ_ERR_IO = -2,
    YZ_ERR_UNSUPPORTED = -3
} yz_status_t;

typedef enum {
    YZ_SOC_GENERIC = 0,
    YZ_SOC_QUALCOMM,
    YZ_SOC_MEDIATEK,
    YZ_SOC_EXYNOS,
    YZ_SOC_UNISOC,
    YZ_SOC_TENSOR,
    YZ_SOC_KIRIN
} yz_soc_vendor_t;

typedef enum {
    YZ_ROOT_NONE = 0,
    YZ_ROOT_MAGISK,
    YZ_ROOT_KERNELSU,
    YZ_ROOT_APATCH
} yz_root_mgr_t;

typedef enum {
    YZ_MOUNT_NONE = 0,
    YZ_MOUNT_MAGISK_MAGIC,
    YZ_MOUNT_METAMODULE_OVERLAY,
    YZ_MOUNT_METAMODULE_MAGIC,
    YZ_MOUNT_METAMODULE_VFS,
    YZ_MOUNT_METAMODULE_BIND
} yz_mount_mode_t;

enum {
    YZ_CAP_SYSCTL_PRINTK    = (1u << 0),
    YZ_CAP_FTRACE           = (1u << 1),
    YZ_CAP_RAMDUMPS         = (1u << 2),
    YZ_CAP_BINDER_LOGS      = (1u << 3),
    YZ_CAP_RESETPROP        = (1u << 4),
    YZ_CAP_APPOPS           = (1u << 5),
    YZ_CAP_WAKEUP_SYSFS     = (1u << 6),
    YZ_CAP_SELINUX_ENFORCE  = (1u << 7)
};

typedef struct {
    char sys_root[YZ_MAX_PATH];
    int sdk_version;
    char android_release[32];
    int kernel_major;
    int kernel_minor;
    int kernel_patch;
    char kernel_release[96];
    char arch[32];
    yz_soc_vendor_t soc_vendor;
    char soc_platform[64];
    char manufacturer[64];
    char brand[64];
    yz_root_mgr_t root_mgr;
    bool has_metamodule_env;
    yz_mount_mode_t mount_mode;
    char metamodule_id[64];
    char metamodule_name[96];
    char resetprop_bin[YZ_MAX_PATH];
    uint32_t capabilities;
} yz_device_info_t;

typedef struct {
    int enabled;
    int aggressive_mode;
    int stub_binaries;
    int reduce_verbose_logs;
    int preserve_crash_logs;
    int trim_kernel_printk;
    int printk_level;
    int disable_ftrace;
    int disable_vendor_diag;
    int disable_ramdumps;
    int wakelock_opt;
    int wakelock_threshold_ms;
    int clean_stale_logs;
    int font_override;
    int boot_stabilize_sec;
} yz_config_t;

typedef struct {
    size_t binaries_stubbed;
    size_t sysfs_applied;
    size_t sysfs_skipped;
    size_t props_applied;
    size_t props_skipped;
    size_t services_stopped;
    size_t processes_killed;
    size_t wakeup_sources_scanned;
    size_t wakeup_disabled;
    size_t apps_wakelock_tuned;
    size_t paths_cleaned;
} yz_apply_stats_t;

/* Path helper */
void yz_resolve_path(const char *sys_root, const char *abs_path, char *out, size_t cap);

/* Core logging */
void yz_log_init(const char *log_path, bool to_stderr);
void yz_log_msg(const char *level, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void yz_log_close(void);

/* Configuration & bootloop recovery */
void yz_config_set_defaults(yz_config_t *cfg);
yz_status_t yz_config_validate(const yz_config_t *cfg);
yz_status_t yz_config_save_atomic(const char *path, const yz_config_t *cfg);
yz_status_t yz_config_load_with_recovery(const char *path, const char *bak_path, yz_config_t *out_cfg);
yz_status_t yz_config_restore_backup(const char *path, const char *bak_path);
bool yz_boot_guard_check_and_arm(const char *sys_root, const char *guard_path, const char *moddir);
void yz_boot_guard_disarm(const char *guard_path);

/* Universal device & capability detection */
void yz_detect_device(const char *sys_root, yz_device_info_t *info);
const char *yz_soc_vendor_name(yz_soc_vendor_t vendor);
const char *yz_root_mgr_name(yz_root_mgr_t mgr);
const char *yz_mount_mode_name(yz_mount_mode_t mode);
bool yz_sysfs_write_str(const char *sys_root, const char *abs_path, const char *val);
bool yz_prop_set(const yz_device_info_t *dev, const char *key, const char *val);

/* Universal metamodule detection & mount delegation */
void yz_metamodule_detect(const char *sys_root, yz_device_info_t *info);
yz_status_t yz_metamodule_prepare_stage(const yz_device_info_t *dev, const char *moddir);

/* Native aggressive logger & binary stubber */
bool yz_is_essential_runtime_binary(const char *bin_name);
void yz_logger_stub_all_binaries(const yz_device_info_t *dev, const yz_config_t *cfg,
                                  const char *moddir, yz_apply_stats_t *stats);
void yz_logger_apply_early(const yz_device_info_t *dev, const yz_config_t *cfg, yz_apply_stats_t *stats);
void yz_logger_apply_late(const yz_device_info_t *dev, const yz_config_t *cfg, yz_apply_stats_t *stats);

/* Native aggressive wakelock optimizer */
bool yz_is_essential_system_package(const char *pkg);
void yz_wakelock_optimize(const yz_device_info_t *dev, const yz_config_t *cfg, yz_apply_stats_t *stats);
void yz_wakelock_restore_all(const yz_device_info_t *dev);

/* Native customizer & uninstaller */
void yz_customizer_run(const yz_device_info_t *dev, const yz_config_t *cfg,
                       const char *moddir, yz_apply_stats_t *stats);
void yz_uninstall_cleanup(const yz_device_info_t *dev, const char *data_dir);

#ifdef __cplusplus
}
#endif

#endif /* YINZERO_H */
