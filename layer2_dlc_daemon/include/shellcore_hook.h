// layer2_dlc_daemon/include/shellcore_hook.h — nullfs mount/unmount & sandbox apply API
#pragma once

#include "overlay_plan.h"

#include <stddef.h>

#define NULLFS_IOV_MAX 8

typedef struct {
    const char *keys[NULLFS_IOV_MAX];
    const char *vals[NULLFS_IOV_MAX];
    size_t pair_count;
} nullfs_mount_spec_t;

typedef struct {
    int (*mount_nullfs)(const char *src_path, const char *dst_path, bool read_only, void *ctx);
    int (*unmount_nullfs)(const char *dst_path, void *ctx);
    int (*write_file_atomic)(const char *dst_path, const void *data, size_t size, void *ctx);
    int (*is_mounted)(const char *dst_path, void *ctx);
    void *ctx;
} dlc_apply_ops_t;

/* Pure helper for exact nullfs mountpoint matching (normalizes trailing slash). */
int dlc_is_exact_nullfs_mount(const char *fstypename, const char *mntonname, const char *target_path);

/* Returns 1 if `path` is already an active nullfs mountpoint (copying source into `out_from`), 0 if not. */
int dlc_path_is_nullfs_mounted(const char *path, char *out_from, size_t out_cap);

/* Build FreeBSD nmount(2) key/value pairs for a nullfs overlay mount. */
int dlc_build_nullfs_spec(const overlay_mount_t *m, nullfs_mount_spec_t *spec);

/* Apply `plan` using caller-provided ops (or default OS syscalls if `ops == NULL`). */
int dlc_apply_overlay_plan_with_ops(const dlc_manifest_t *manifest,
                                    const overlay_plan_t *plan,
                                    const dlc_apply_ops_t *ops);

int dlc_apply_overlay_plan(const dlc_manifest_t *manifest, const overlay_plan_t *plan);

/* Unmount previously applied overlay paths in reverse order (ignores already-unmounted paths). */
int dlc_unmount_overlay_paths_with_ops(const char (*paths)[DLC_PATH_MAX],
                                       size_t count,
                                       const dlc_apply_ops_t *ops);

int dlc_unmount_overlay_paths(const char (*paths)[DLC_PATH_MAX], size_t count);
