// layer2_dlc_daemon/src/main.c — Layer 2 minimal DLC/Overlay daemon (PS5 14.00-14.42)

#include "dlc_log.h"
#include "dlc_scanner.h"
#include "dlc_types.h"
#include "overlay_plan.h"
#include "param_json.h"
#include "shellcore_hook.h"

#include <dirent.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#if defined(__PROSPERO__)
extern uint32_t kernel_get_fw_version(void);
#endif

#define MAX_ACTIVE_SANDBOXES    16
#define SANDBOX_NAME_MAX        64
#define SANDBOX_WAIT_MAX_POLLS  10U
#define SANDBOX_APPLY_MAX_RETRY 5U
#define POLL_IDLE_US            500000U
#define POLL_FAST_US            150000U
#define DEFAULT_SPRX_DIR        "/data/kstuff-dlc/sprx"
#define DEFAULT_STAGE_ROOT      "/data/kstuff-dlc/stage"
#define SANDBOX_ROOT            "/mnt/sandbox"
#define DATA_DLC_ROOT           "/data/dlc"

typedef struct {
    char sandbox_name[SANDBOX_NAME_MAX];
    char title_id[DLC_TITLE_ID_LEN + 1];
    char app0_path[DLC_PATH_MAX];
    char mounted_paths[OVERLAY_MAX_MOUNTS][DLC_PATH_MAX];
    size_t mounted_count;
    unsigned wait_polls;
    unsigned apply_retries;
    bool has_stage_dir;
    bool done;
} active_sandbox_t;

static active_sandbox_t g_active[MAX_ACTIVE_SANDBOXES];
static size_t g_active_count = 0;
static volatile sig_atomic_t g_running = 1;

static void handle_sig(int sig) {
    (void)sig;
    g_running = 0;
}

static bool dir_exists(const char *path) {
    struct stat st;
    return path && path[0] != '\0' && stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static bool file_readable(const char *path) {
    struct stat st;
    return path && path[0] != '\0' && stat(path, &st) == 0;
}

/* Wait until app0 has either sce_sys/param.json or eboot.bin populated by SceShellCore,
 * and give sce_module up to 1 extra poll to appear if not mounted yet. */
static bool app0_is_ready(const char *app0, unsigned wait_polls) {
    char pjson[DLC_PATH_MAX + 32];
    char eboot[DLC_PATH_MAX + 32];
    char sce_mod[DLC_PATH_MAX + 32];
    bool has_base = false;
    if (snprintf(pjson, sizeof(pjson), "%s/sce_sys/param.json", app0) < (int)sizeof(pjson) &&
        file_readable(pjson)) {
        has_base = true;
    } else if (snprintf(eboot, sizeof(eboot), "%s/eboot.bin", app0) < (int)sizeof(eboot) &&
               file_readable(eboot)) {
        has_base = true;
    }
    if (!has_base) {
        return false;
    }
    if (wait_polls == 0 &&
        snprintf(sce_mod, sizeof(sce_mod), "%s/sce_module", app0) < (int)sizeof(sce_mod) &&
        !dir_exists(sce_mod)) {
        return false;
    }
    return true;
}

/* Match PS5 sandbox directory names like "PPSA01234_000" or "CUSA01234_000". */
static bool parse_sandbox_title(const char *name, char *tid_out) {
    if (!name || strlen(name) < DLC_TITLE_ID_LEN + 2 || name[DLC_TITLE_ID_LEN] != '_') {
        return false;
    }
    if (strncmp(name, "PPSA", 4) != 0 && strncmp(name, "CUSA", 4) != 0) {
        return false;
    }
    memcpy(tid_out, name, DLC_TITLE_ID_LEN);
    tid_out[DLC_TITLE_ID_LEN] = '\0';
    return true;
}

static active_sandbox_t *find_or_alloc_sandbox(const char *name, const char *tid, const char *app0) {
    for (size_t i = 0; i < g_active_count; i++) {
        if (strcmp(g_active[i].sandbox_name, name) == 0) {
            return &g_active[i];
        }
    }
    if (g_active_count >= MAX_ACTIVE_SANDBOXES) {
        return NULL;
    }
    active_sandbox_t *slot = &g_active[g_active_count++];
    memset(slot, 0, sizeof(*slot));
    snprintf(slot->sandbox_name, SANDBOX_NAME_MAX, "%.63s", name);
    snprintf(slot->title_id, sizeof(slot->title_id), "%.9s", tid);
    snprintf(slot->app0_path, DLC_PATH_MAX, "%s", app0);
    return slot;
}

/* Evict sandboxes whose app0 vanished and unmount any remaining nullfs overlays in reverse order. */
static void prune_closed_sandboxes(void) {
    size_t out = 0;
    for (size_t i = 0; i < g_active_count; i++) {
        if (dir_exists(g_active[i].app0_path)) {
            if (out != i) {
                g_active[out] = g_active[i];
            }
            out++;
        } else {
            dlc_logf(DLC_LOG_DEBUG, "sandbox closed: %s (unmounting %zu overlay path(s))",
                     g_active[i].sandbox_name, g_active[i].mounted_count);
            if (g_active[i].mounted_count > 0) {
                (void)dlc_unmount_overlay_paths(g_active[i].mounted_paths,
                                                g_active[i].mounted_count);
            }
            if (g_active[i].has_stage_dir) {
                dlc_cleanup_stage_dir(g_active[i].title_id, DEFAULT_STAGE_ROOT);
            }
        }
    }
    g_active_count = out;
}

static void check_sprx_staging(void) {
    static const char *const sprxs[3] = {
        "libSceAppContent.sprx",
        "libSceNpEntitlementAccess.sprx",
        "libSceGameUpdate.sprx",
    };
    int present = 0;
    for (size_t i = 0; i < 3; i++) {
        char path[DLC_PATH_MAX];
        struct stat st;
        snprintf(path, sizeof(path), "%s/%s", DEFAULT_SPRX_DIR, sprxs[i]);
        if (stat(path, &st) == 0 && S_ISREG(st.st_mode)) {
            present++;
            dlc_logf(DLC_LOG_DEBUG, "staged sprx ok: %s (%ld bytes)", path, (long)st.st_size);
        } else {
            dlc_logf(DLC_LOG_DEBUG, "staged sprx absent: %s (errno=%d)", path, errno);
        }
    }
    dlc_logf(DLC_LOG_INFO, "sprx staging dir %s: %d/3 dlc_emu modules found", DEFAULT_SPRX_DIR, present);
}

static bool dir_has_addcont_or_ini(const char *dir) {
    char ini[DLC_PATH_MAX + 32];
    if (snprintf(ini, sizeof(ini), "%s/dlc_emu.ini", dir) < (int)sizeof(ini) && file_readable(ini)) {
        return true;
    }
    DIR *d = opendir(dir);
    if (!d) {
        return false;
    }
    bool found = false;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (strncmp(ent->d_name, "addcont", 7) == 0) {
            char sub[DLC_PATH_MAX * 2 + 64];
            int sn = snprintf(sub, sizeof(sub), "%s/%s", dir, ent->d_name);
            if (sn > 0 && (size_t)sn < sizeof(sub) && dir_exists(sub)) {
                found = true;
                break;
            }
        }
    }
    closedir(d);
    return found;
}

static void find_dlc_root_for_title(const char *tid, char *out, size_t cap) {
    static const char *const roots[] = {
        DATA_DLC_ROOT,
        "/mnt/usb0/dlc",
        "/mnt/usb1/dlc",
        "/mnt/usb2/dlc",
        "/mnt/usb3/dlc",
        "/mnt/ext0/dlc",
        "/mnt/ext1/dlc",
    };
    static const char *const hb_roots[] = {
        "/data/homebrew",
        "/mnt/usb0/homebrew",
        "/mnt/usb1/homebrew",
        "/mnt/usb2/homebrew",
        "/mnt/usb3/homebrew",
    };
    out[0] = '\0';
    for (size_t i = 0; i < sizeof(roots) / sizeof(roots[0]); i++) {
        char cand[DLC_PATH_MAX];
        int n = snprintf(cand, sizeof(cand), "%s/%s", roots[i], tid);
        if (n > 0 && (size_t)n < sizeof(cand) && dir_exists(cand)) {
            snprintf(out, cap, "%s", cand);
            dlc_logf(DLC_LOG_DEBUG, "%s: found DLC root %s", tid, out);
            return;
        }
    }
    for (size_t i = 0; i < sizeof(hb_roots) / sizeof(hb_roots[0]); i++) {
        char cand[DLC_PATH_MAX];
        int n = snprintf(cand, sizeof(cand), "%s/%s/dlc", hb_roots[i], tid);
        if (n > 0 && (size_t)n < sizeof(cand) && dir_exists(cand)) {
            snprintf(out, cap, "%s", cand);
            dlc_logf(DLC_LOG_DEBUG, "%s: found homebrew DLC root %s", tid, out);
            return;
        }
        n = snprintf(cand, sizeof(cand), "%s/%s", hb_roots[i], tid);
        if (n > 0 && (size_t)n < sizeof(cand) && dir_exists(cand) && dir_has_addcont_or_ini(cand)) {
            snprintf(out, cap, "%s", cand);
            dlc_logf(DLC_LOG_DEBUG, "%s: found homebrew title DLC root %s", tid, out);
            return;
        }
    }
}

static bool scan_active_sandboxes(dlc_manifest_t *manifest, overlay_plan_t *plan) {
    prune_closed_sandboxes();

    DIR *d = opendir(SANDBOX_ROOT);
    if (!d) {
        dlc_logf(DLC_LOG_DEBUG, "opendir(%s) failed (errno=%d: %s)", SANDBOX_ROOT, errno, strerror(errno));
        return false;
    }

    bool any_pending = false;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        char tid[DLC_TITLE_ID_LEN + 1];
        if (!parse_sandbox_title(ent->d_name, tid) || strlen(ent->d_name) >= SANDBOX_NAME_MAX) {
            continue;
        }

        char app0[DLC_PATH_MAX];
        int n = snprintf(app0, sizeof(app0), "%s/%.63s/app0", SANDBOX_ROOT, ent->d_name);
        if (n < 0 || (size_t)n >= sizeof(app0) || !dir_exists(app0)) {
            continue;
        }

        active_sandbox_t *slot = find_or_alloc_sandbox(ent->d_name, tid, app0);
        if (!slot || slot->done) {
            continue;
        }

        if (strncmp(tid, "CUSA", 4) == 0) {
            dlc_logf(DLC_LOG_DEBUG, "%s: PS4 sandbox %.63s stays on Layer 1 native kstuff path",
                     tid, ent->d_name);
            slot->done = true;
            continue;
        }

        if (!app0_is_ready(app0, slot->wait_polls) && slot->wait_polls < SANDBOX_WAIT_MAX_POLLS) {
            slot->wait_polls++;
            dlc_logf(DLC_LOG_DEBUG, "%s: waiting for %s initialization (%u/%u)",
                     tid, app0, slot->wait_polls, SANDBOX_WAIT_MAX_POLLS);
            any_pending = true;
            continue;
        }

        char dlc_root[DLC_PATH_MAX];
        find_dlc_root_for_title(tid, dlc_root, sizeof(dlc_root));

        if (dlc_scan_title_dirs(tid, app0, dlc_root, DEFAULT_SPRX_DIR, manifest) != 0) {
            dlc_logf(DLC_LOG_WARN, "%s: sandbox scan failed (%s)", tid, app0);
            slot->done = true;
            continue;
        }
        snprintf(manifest->sandbox_app0, sizeof(manifest->sandbox_app0), "%s", app0);

        if (dlc_build_overlay_plan(manifest, plan) != 0) {
            dlc_logf(DLC_LOG_WARN, "%s: failed to build overlay plan", tid);
            slot->done = true;
            continue;
        }

        dlc_logf(DLC_LOG_DEBUG, "%s (%s): entries=%zu route=%s mounts=%zu",
                 tid, ent->d_name, manifest->count,
                 plan->route == DLC_ROUTE_USERLAND_OVERLAY ? "USERLAND_OVERLAY" : "NATIVE_KSTUFF",
                 plan->mount_count);

        if (plan->route == DLC_ROUTE_USERLAND_OVERLAY) {
            if (plan->inject_dlc_emu_sprx && manifest->dlc_emu_sprx_dir[0] != '\0') {
                char sce_mod_dst[DLC_PATH_MAX + 32];
                char existing_from[DLC_PATH_MAX];
                bool already_mounted = false;
                int sn = snprintf(sce_mod_dst, sizeof(sce_mod_dst), "%s/sce_module", app0);
                if (sn > 0 && (size_t)sn < sizeof(sce_mod_dst) &&
                    dlc_path_is_nullfs_mounted(sce_mod_dst, existing_from, sizeof(existing_from)) > 0) {
                    already_mounted = true;
                    dlc_logf(DLC_LOG_DEBUG,
                             "%s: reusing active sce_module nullfs mount (%s -> %s)",
                             tid, existing_from, sce_mod_dst);
                    if (strncmp(existing_from, DEFAULT_STAGE_ROOT, strlen(DEFAULT_STAGE_ROOT)) == 0) {
                        slot->has_stage_dir = true;
                    }
                }
                if (!already_mounted) {
                    char merged_dir[DLC_PATH_MAX];
                    if (dlc_prepare_merged_sce_module(tid, app0, manifest->dlc_emu_sprx_dir,
                                                      DEFAULT_STAGE_ROOT, merged_dir, sizeof(merged_dir)) != 0) {
                        slot->apply_retries++;
                        dlc_logf(DLC_LOG_ERROR,
                                 "sce_module merge attempt %u/%u failed for %s in %s (errno=%d: %s)",
                                 slot->apply_retries, SANDBOX_APPLY_MAX_RETRY,
                                 tid, app0, errno, strerror(errno));
                        if (slot->apply_retries >= SANDBOX_APPLY_MAX_RETRY) {
                            slot->done = true;
                        } else {
                            any_pending = true;
                        }
                        continue;
                    }
                    if (strcmp(merged_dir, manifest->dlc_emu_sprx_dir) != 0) {
                        slot->has_stage_dir = true;
                        for (size_t m = 0; m < plan->mount_count; m++) {
                            if (strcmp(plan->mounts[m].src_path, manifest->dlc_emu_sprx_dir) == 0) {
                                snprintf(plan->mounts[m].src_path, sizeof(plan->mounts[m].src_path), "%s", merged_dir);
                            }
                        }
                        snprintf(manifest->dlc_emu_sprx_dir, sizeof(manifest->dlc_emu_sprx_dir), "%s", merged_dir);
                    }
                }
            }

            if (dlc_apply_overlay_plan(manifest, plan) == 0) {
                for (size_t m = 0; m < plan->mount_count && m < OVERLAY_MAX_MOUNTS; m++) {
                    snprintf(slot->mounted_paths[m], DLC_PATH_MAX, "%s", plan->mounts[m].dst_path);
                }
                slot->mounted_count = plan->mount_count;
                slot->done = true;
                dlc_logf(DLC_LOG_INFO, "applied overlay for %s in %s (%zu entries, %zu mounts)",
                         tid, app0, manifest->count, plan->mount_count);
            } else {
                int apply_errno = errno;
                slot->apply_retries++;
                if (slot->has_stage_dir) {
                    dlc_cleanup_stage_dir(tid, DEFAULT_STAGE_ROOT);
                    slot->has_stage_dir = false;
                }
                if (apply_errno == EROFS) {
                    dlc_logf(DLC_LOG_WARN,
                             "overlay skipped for %s in %s: app0 is read-only (EROFS); staying on Layer 1 native path",
                             tid, app0);
                    slot->done = true;
                } else {
                    dlc_logf(DLC_LOG_ERROR,
                             "overlay apply attempt %u/%u failed for %s in %s (errno=%d: %s)",
                             slot->apply_retries, SANDBOX_APPLY_MAX_RETRY,
                             tid, app0, apply_errno, strerror(apply_errno));
                    if (slot->apply_retries >= SANDBOX_APPLY_MAX_RETRY) {
                        slot->done = true;
                    } else {
                        any_pending = true;
                    }
                }
            }
        } else {
            slot->done = true;
        }
    }

    closedir(d);
    return any_pending;
}

int main(void) {
    signal(SIGPIPE, SIG_IGN);
    signal(SIGINT, handle_sig);
    signal(SIGTERM, handle_sig);

    dlc_log_init("dlc_daemon", DLC_LOG_DEFAULT_PATH, DLC_LOG_MARKER_PATH);

#if defined(__PROSPERO__)
    uint32_t fw = kernel_get_fw_version();
    dlc_logf(DLC_LOG_INFO, "Layer 2 active fw=0x%08x pid=%lu (debug=%d, file_log=%d)",
             fw, (unsigned long)getpid(), DLC_DEBUG, dlc_log_is_debug() ? 1 : 0);
#else
    dlc_logf(DLC_LOG_INFO, "Layer 2 active fw=host pid=%lu (debug=%d, file_log=%d)",
             (unsigned long)getpid(), DLC_DEBUG, dlc_log_is_debug() ? 1 : 0);
#endif
    dlc_logf(DLC_LOG_INFO, "watching %s + %s (PS4 CUSA* stays on Layer 1)", SANDBOX_ROOT, DATA_DLC_ROOT);
    check_sprx_staging();

    dlc_manifest_t *manifest = calloc(1, sizeof(*manifest));
    overlay_plan_t *plan = calloc(1, sizeof(*plan));
    if (!manifest || !plan) {
        dlc_logf(DLC_LOG_ERROR, "failed to allocate Layer 2 scratch buffers");
        free(manifest);
        free(plan);
        dlc_log_shutdown();
        return 1;
    }

    while (g_running) {
        bool any_pending = scan_active_sandboxes(manifest, plan);
        usleep(any_pending ? POLL_FAST_US : POLL_IDLE_US);
    }

    prune_closed_sandboxes();
    free(manifest);
    free(plan);
    dlc_logf(DLC_LOG_INFO, "exiting cleanly");
    dlc_log_shutdown();
    return 0;
}
