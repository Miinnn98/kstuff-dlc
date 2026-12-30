// layer2_dlc_daemon/src/shellcore_hook.c — nullfs mount/unmount & atomic dlc_emu.ini writer

#include "shellcore_hook.h"
#include "dlc_log.h"
#include "ini_gen.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#if defined(__PROSPERO__) || defined(__FreeBSD__)
#include <sys/param.h>
#include <sys/mount.h>
#include <sys/uio.h>
#endif

int dlc_build_nullfs_spec(const overlay_mount_t *m, nullfs_mount_spec_t *spec) {
    if (!m || !spec || m->src_path[0] == '\0' || m->dst_path[0] == '\0') {
        return -1;
    }

    memset(spec, 0, sizeof(*spec));
    spec->keys[0] = "fstype";
    spec->vals[0] = "nullfs";
    spec->keys[1] = "fspath";
    spec->vals[1] = m->dst_path;
    spec->keys[2] = "from";
    spec->vals[2] = m->src_path;
    spec->pair_count = 3;

    if (m->read_only) {
        spec->keys[3] = "ro";
        spec->vals[3] = "";
        spec->pair_count = 4;
    }
    return 0;
}

static size_t trimmed_path_len(const char *p) {
    size_t len = strlen(p);
    while (len > 1 && p[len - 1] == '/') {
        len--;
    }
    return len;
}

int dlc_is_exact_nullfs_mount(const char *fstypename, const char *mntonname, const char *target_path) {
    if (!fstypename || !mntonname || !target_path || target_path[0] == '\0') {
        return 0;
    }
    if (strcmp(fstypename, "nullfs") != 0) {
        return 0;
    }
    size_t ml = trimmed_path_len(mntonname);
    size_t tl = trimmed_path_len(target_path);
    return (ml == tl && strncmp(mntonname, target_path, tl) == 0) ? 1 : 0;
}

int dlc_path_is_nullfs_mounted(const char *path, char *out_from, size_t out_cap) {
    if (out_from && out_cap > 0) {
        out_from[0] = '\0';
    }
    if (!path || path[0] == '\0') {
        return 0;
    }
#if defined(__PROSPERO__) || defined(__FreeBSD__)
    struct statfs sfs;
    if (statfs(path, &sfs) != 0) {
        return 0;
    }
    if (!dlc_is_exact_nullfs_mount(sfs.f_fstypename, sfs.f_mntonname, path)) {
        return 0;
    }
    if (out_from && out_cap > 0) {
        snprintf(out_from, out_cap, "%s", sfs.f_mntfromname);
    }
    return 1;
#else
    return 0;
#endif
}

static int default_is_mounted(const char *dst_path, void *ctx) {
    (void)ctx;
    return dlc_path_is_nullfs_mounted(dst_path, NULL, 0);
}

static int ensure_dir_exists(const char *path) {
    struct stat st;
    if (stat(path, &st) == 0) {
        return S_ISDIR(st.st_mode) ? 0 : -1;
    }
    if (mkdir(path, 0755) == 0 || errno == EEXIST) {
        return 0;
    }
    return -1;
}

static int default_mount_nullfs(const char *src_path, const char *dst_path, bool read_only, void *ctx) {
    (void)ctx;
    overlay_mount_t m;
    memset(&m, 0, sizeof(m));
    snprintf(m.src_path, sizeof(m.src_path), "%s", src_path);
    snprintf(m.dst_path, sizeof(m.dst_path), "%s", dst_path);
    m.read_only = read_only;

    nullfs_mount_spec_t spec;
    if (dlc_build_nullfs_spec(&m, &spec) != 0) {
        return -1;
    }

#if defined(__PROSPERO__) || defined(__FreeBSD__)
    struct stat st_src, st_dst;
    int src_ok = (stat(src_path, &st_src) == 0);
    if (ensure_dir_exists(dst_path) != 0) {
        dlc_logf(DLC_LOG_WARN, "mkdir(%s) before nmount failed (errno=%d: %s)",
                 dst_path, errno, strerror(errno));
    }
    int dst_ok = (stat(dst_path, &st_dst) == 0);
    struct iovec iov[NULLFS_IOV_MAX * 2];
    size_t idx = 0;
    for (size_t i = 0; i < spec.pair_count; i++) {
        iov[idx].iov_base = (void *)(uintptr_t)spec.keys[i];
        iov[idx].iov_len = strlen(spec.keys[i]) + 1;
        idx++;
        iov[idx].iov_base = (void *)(uintptr_t)spec.vals[i];
        iov[idx].iov_len = strlen(spec.vals[i]) + 1;
        idx++;
    }
    int flags = read_only ? MNT_RDONLY : 0;
    if (nmount(iov, (u_int)idx, flags) < 0) {
        dlc_logf(DLC_LOG_ERROR,
                 "nmount(%s -> %s) failed (errno=%d: %s, src_exists=%d, dst_exists=%d, uid=%lu)",
                 src_path, dst_path, errno, strerror(errno), src_ok, dst_ok,
                 (unsigned long)getuid());
        return -1;
    }
    dlc_logf(DLC_LOG_DEBUG, "nmount(%s -> %s, ro=%d) ok", src_path, dst_path, (int)read_only);
    return 0;
#else
    (void)ensure_dir_exists;
    dlc_logf(DLC_LOG_DEBUG, "nullfs mount (host stub): %s -> %s (ro=%d)",
             src_path, dst_path, (int)read_only);
    return 0;
#endif
}

static int default_unmount_nullfs(const char *dst_path, void *ctx) {
    (void)ctx;
    if (!dst_path || dst_path[0] == '\0') {
        return 0;
    }
#if defined(__PROSPERO__) || defined(__FreeBSD__)
    if (unmount(dst_path, MNT_FORCE) == 0) {
        dlc_logf(DLC_LOG_DEBUG, "unmount(%s) ok", dst_path);
        return 0;
    }
    if (errno == ENOENT || errno == EINVAL) {
        /* Already unmounted by SceShellCore when sandbox tore down. */
        return 0;
    }
    dlc_logf(DLC_LOG_WARN, "unmount(%s) failed (errno=%d: %s)", dst_path, errno, strerror(errno));
    return -1;
#else
    dlc_logf(DLC_LOG_DEBUG, "nullfs unmount (host stub): %s", dst_path);
    return 0;
#endif
}

static int default_write_file_atomic(const char *dst_path, const void *data, size_t size, void *ctx) {
    (void)ctx;
    if (!dst_path || !data) {
        return -1;
    }
    /* Keep temp file in the exact same directory as dst_path so rename() never hits EXDEV. */
    char tmp_path[DLC_PATH_MAX + 8];
    int n = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", dst_path);
    if (n < 0 || (size_t)n >= sizeof(tmp_path)) {
        return -1;
    }
    FILE *fp = fopen(tmp_path, "wb");
    if (!fp) {
        int saved_errno = errno;
        dlc_logf(DLC_LOG_ERROR, "fopen(%s) failed (errno=%d: %s)", tmp_path, saved_errno, strerror(saved_errno));
        errno = saved_errno;
        return -1;
    }
    size_t written = fwrite(data, 1, size, fp);
    int close_rc = fclose(fp);
    if (written != size || close_rc != 0) {
        int saved_errno = errno;
        dlc_logf(DLC_LOG_ERROR, "write/close(%s) failed (errno=%d: %s)", tmp_path, saved_errno, strerror(saved_errno));
        unlink(tmp_path);
        errno = saved_errno;
        return -1;
    }
    if (rename(tmp_path, dst_path) != 0) {
        int saved_errno = errno;
        dlc_logf(DLC_LOG_ERROR, "rename(%s -> %s) failed (errno=%d: %s)",
                 tmp_path, dst_path, saved_errno, strerror(saved_errno));
        unlink(tmp_path);
        errno = saved_errno;
        return -1;
    }
    return 0;
}

static void rollback_mounts(const char *const *paths,
                            size_t mounted,
                            int (*unmount_fn)(const char *, void *),
                            void *ctx) {
    for (size_t rev = mounted; rev > 0; rev--) {
        (void)unmount_fn(paths[rev - 1], ctx);
    }
}

int dlc_apply_overlay_plan_with_ops(const dlc_manifest_t *manifest,
                                    const overlay_plan_t *plan,
                                    const dlc_apply_ops_t *ops) {
    if (!manifest || !plan) {
        return -1;
    }
    if (plan->route == DLC_ROUTE_NATIVE_KSTUFF) {
        return 0;
    }

    if (plan->inject_dlc_emu_sprx && manifest->dlc_emu_sprx_dir[0] == '\0') {
        dlc_logf(DLC_LOG_WARN,
                 "%s: overlay requested but dlc_emu sprx dir missing; sce_module overlay skipped",
                 manifest->title_id);
    }

    int (*mount_fn)(const char *, const char *, bool, void *) =
        (ops && ops->mount_nullfs) ? ops->mount_nullfs : default_mount_nullfs;
    int (*unmount_fn)(const char *, void *) =
        (ops && ops->unmount_nullfs) ? ops->unmount_nullfs : default_unmount_nullfs;
    int (*write_fn)(const char *, const void *, size_t, void *) =
        (ops && ops->write_file_atomic) ? ops->write_file_atomic : default_write_file_atomic;
    int (*is_mounted_fn)(const char *, void *) = (ops && ops->is_mounted)
        ? ops->is_mounted
        : (ops ? NULL : default_is_mounted);
    void *ctx = ops ? ops->ctx : NULL;

    const char *undo_paths[OVERLAY_MAX_MOUNTS];
    size_t undo_count = 0;
    for (size_t i = 0; i < plan->mount_count; i++) {
        const overlay_mount_t *m = &plan->mounts[i];
        if (is_mounted_fn && is_mounted_fn(m->dst_path, ctx) > 0) {
            dlc_logf(DLC_LOG_DEBUG, "%s: nullfs target already active, skipping re-mount: %s",
                     manifest->title_id, m->dst_path);
            continue;
        }
        if (mount_fn(m->src_path, m->dst_path, m->read_only, ctx) != 0) {
            rollback_mounts(undo_paths, undo_count, unmount_fn, ctx);
            return -1;
        }
        if (undo_count < OVERLAY_MAX_MOUNTS) {
            undo_paths[undo_count++] = m->dst_path;
        }
    }

    if (plan->generate_ini) {
        enum { INI_BUF_CAP = 16384 };
        char *ini_buf = malloc(INI_BUF_CAP);
        if (!ini_buf) {
            rollback_mounts(undo_paths, undo_count, unmount_fn, ctx);
            return -1;
        }
        int bytes = dlc_ini_generate(manifest, ini_buf, INI_BUF_CAP);
        if (bytes < 0) {
            free(ini_buf);
            rollback_mounts(undo_paths, undo_count, unmount_fn, ctx);
            return -1;
        }
        const char *root = (manifest->sandbox_app0[0] != '\0') ? manifest->sandbox_app0
                         : (manifest->game_root[0] != '\0' ? manifest->game_root : "/app0");
        char ini_path[DLC_PATH_MAX + 32];
        int n = snprintf(ini_path, sizeof(ini_path), "%s/dlc_emu.ini", root);
        if (n < 0 || (size_t)n >= sizeof(ini_path)) {
            free(ini_buf);
            rollback_mounts(undo_paths, undo_count, unmount_fn, ctx);
            return -1;
        }
        int wrc = write_fn(ini_path, ini_buf, (size_t)bytes, ctx);
        int saved_errno = errno;
        free(ini_buf);
        if (wrc != 0) {
            rollback_mounts(undo_paths, undo_count, unmount_fn, ctx);
            errno = saved_errno;
            return -1;
        }
        dlc_logf(DLC_LOG_DEBUG, "wrote %s (%d bytes)", ini_path, bytes);
    }

    return 0;
}

int dlc_apply_overlay_plan(const dlc_manifest_t *manifest, const overlay_plan_t *plan) {
    return dlc_apply_overlay_plan_with_ops(manifest, plan, NULL);
}

int dlc_unmount_overlay_paths_with_ops(const char (*paths)[DLC_PATH_MAX],
                                       size_t count,
                                       const dlc_apply_ops_t *ops) {
    if (!paths || count == 0) {
        return 0;
    }
    int (*unmount_fn)(const char *, void *) =
        (ops && ops->unmount_nullfs) ? ops->unmount_nullfs : default_unmount_nullfs;
    void *ctx = ops ? ops->ctx : NULL;

    int status = 0;
    for (size_t rev = count; rev > 0; rev--) {
        if (unmount_fn(paths[rev - 1], ctx) != 0) {
            status = -1;
        }
    }
    return status;
}

int dlc_unmount_overlay_paths(const char (*paths)[DLC_PATH_MAX], size_t count) {
    return dlc_unmount_overlay_paths_with_ops(paths, count, NULL);
}
