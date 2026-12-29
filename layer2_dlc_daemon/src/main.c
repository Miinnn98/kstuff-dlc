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
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#if defined(__PROSPERO__)
extern uint32_t kernel_get_fw_version(void);
#endif

#define MAX_ACTIVE_SANDBOXES 64
#define SANDBOX_NAME_MAX     64
#define DEFAULT_SPRX_DIR     "/data/kstuff-dlc/sprx"
#define SANDBOX_ROOT         "/mnt/sandbox"
#define DATA_DLC_ROOT        "/data/dlc"

typedef struct {
    char sandbox_name[SANDBOX_NAME_MAX];
    char app0_path[DLC_PATH_MAX];
} active_sandbox_t;

static volatile sig_atomic_t g_running = 1;

static void handle_sig(int sig) {
    (void)sig;
    g_running = 0;
}

static bool dir_exists(const char *path) {
    struct stat st;
    return path && path[0] != '\0' && stat(path, &st) == 0 && S_ISDIR(st.st_mode);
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

static bool sandbox_is_tracked(const active_sandbox_t *active, size_t count, const char *name) {
    for (size_t i = 0; i < count; i++) {
        if (strcmp(active[i].sandbox_name, name) == 0) {
            return true;
        }
    }
    return false;
}

/* Evict sandboxes whose app0 directory vanished so relaunching re-applies cleanly. */
static void prune_closed_sandboxes(active_sandbox_t *active, size_t *count) {
    size_t out = 0;
    for (size_t i = 0; i < *count; i++) {
        if (dir_exists(active[i].app0_path)) {
            if (out != i) {
                active[out] = active[i];
            }
            out++;
        } else {
            dlc_logf(DLC_LOG_DEBUG, "sandbox closed: %s", active[i].sandbox_name);
        }
    }
    *count = out;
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
}

static void scan_active_sandboxes(active_sandbox_t *active, size_t *active_count) {
    prune_closed_sandboxes(active, active_count);

    DIR *d = opendir(SANDBOX_ROOT);
    if (!d) {
        dlc_logf(DLC_LOG_DEBUG, "opendir(%s) failed (errno=%d: %s)", SANDBOX_ROOT, errno, strerror(errno));
        return;
    }

    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        char tid[DLC_TITLE_ID_LEN + 1];
        if (!parse_sandbox_title(ent->d_name, tid)) {
            continue;
        }
        if (strlen(ent->d_name) >= SANDBOX_NAME_MAX) {
            continue;
        }
        if (sandbox_is_tracked(active, *active_count, ent->d_name)) {
            continue;
        }

        char app0[DLC_PATH_MAX];
        int n = snprintf(app0, sizeof(app0), "%s/%.63s/app0", SANDBOX_ROOT, ent->d_name);
        if (n < 0 || (size_t)n >= sizeof(app0) || !dir_exists(app0)) {
            continue;
        }

        if (strncmp(tid, "CUSA", 4) == 0) {
            dlc_logf(DLC_LOG_DEBUG, "%s: PS4 sandbox %.63s stays on Layer 1 native kstuff path", tid, ent->d_name);
            if (*active_count < MAX_ACTIVE_SANDBOXES) {
                snprintf(active[*active_count].sandbox_name, SANDBOX_NAME_MAX, "%.63s", ent->d_name);
                memcpy(active[*active_count].app0_path, app0, (size_t)n + 1);
                (*active_count)++;
            }
            continue;
        }

        char dlc_root[DLC_PATH_MAX];
        find_dlc_root_for_title(tid, dlc_root, sizeof(dlc_root));

        dlc_manifest_t manifest;
        if (dlc_scan_title_dirs(tid, app0, dlc_root, DEFAULT_SPRX_DIR, &manifest) != 0) {
            dlc_logf(DLC_LOG_WARN, "%s: sandbox scan failed (%s)", tid, app0);
            continue;
        }
        snprintf(manifest.sandbox_app0, sizeof(manifest.sandbox_app0), "%s", app0);

        overlay_plan_t plan;
        if (dlc_build_overlay_plan(&manifest, &plan) != 0) {
            dlc_logf(DLC_LOG_WARN, "%s: failed to build overlay plan", tid);
            continue;
        }

        dlc_logf(DLC_LOG_DEBUG, "%s (%s): entries=%zu route=%s mounts=%zu",
                 tid, ent->d_name, manifest.count,
                 plan.route == DLC_ROUTE_USERLAND_OVERLAY ? "USERLAND_OVERLAY" : "NATIVE_KSTUFF",
                 plan.mount_count);

        if (plan.route == DLC_ROUTE_USERLAND_OVERLAY) {
            if (dlc_apply_overlay_plan(&manifest, &plan) == 0) {
                dlc_logf(DLC_LOG_INFO, "applied overlay for %s in %s (%zu entries, %zu mounts)",
                         tid, app0, manifest.count, plan.mount_count);
            } else {
                dlc_logf(DLC_LOG_ERROR, "overlay apply failed for %s in %s (errno=%d: %s)",
                         tid, app0, errno, strerror(errno));
            }
        }

        if (*active_count < MAX_ACTIVE_SANDBOXES) {
            snprintf(active[*active_count].sandbox_name, SANDBOX_NAME_MAX, "%.63s", ent->d_name);
            memcpy(active[*active_count].app0_path, app0, (size_t)n + 1);
            (*active_count)++;
        }
    }

    closedir(d);
}

int main(void) {
    signal(SIGPIPE, SIG_IGN);
    signal(SIGINT, handle_sig);
    signal(SIGTERM, handle_sig);

    dlc_log_init("dlc_daemon", DLC_LOG_DEFAULT_PATH, DLC_LOG_MARKER_PATH);

#if defined(__PROSPERO__)
    uint32_t fw = kernel_get_fw_version();
    dlc_logf(DLC_LOG_INFO, "Layer 2 active fw=0x%08x (debug=%d, file_log=%d)",
             fw, DLC_DEBUG, dlc_log_is_debug() ? 1 : 0);
#else
    dlc_logf(DLC_LOG_INFO, "Layer 2 active fw=host (debug=%d, file_log=%d)",
             DLC_DEBUG, dlc_log_is_debug() ? 1 : 0);
#endif
    dlc_logf(DLC_LOG_INFO, "watching %s + %s (PS4 CUSA* stays on Layer 1)", SANDBOX_ROOT, DATA_DLC_ROOT);
    check_sprx_staging();

    active_sandbox_t active[MAX_ACTIVE_SANDBOXES];
    size_t active_count = 0;

    while (g_running) {
        scan_active_sandboxes(active, &active_count);
        sleep(2);
    }

    dlc_logf(DLC_LOG_INFO, "exiting cleanly");
    dlc_log_shutdown();
    return 0;
}
