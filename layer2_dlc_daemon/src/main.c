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

#define MAX_APPLIED_TITLES 128
#define DEFAULT_SPRX_DIR   "/data/kstuff-dlc/sprx"
#define USER_APP_ROOT      "/user/app"
#define DATA_DLC_ROOT      "/data/dlc"

static volatile sig_atomic_t g_running = 1;

static void handle_sig(int sig) {
    (void)sig;
    g_running = 0;
}

static bool is_ps5_title_id(const char *name) {
    return name && strlen(name) == DLC_TITLE_ID_LEN && strncmp(name, "PPSA", 4) == 0;
}

static bool is_ps4_title_id(const char *name) {
    return name && strlen(name) == DLC_TITLE_ID_LEN && strncmp(name, "CUSA", 4) == 0;
}

static bool title_already_applied(const char applied[][DLC_TITLE_ID_LEN + 1], size_t count, const char *tid) {
    for (size_t i = 0; i < count; i++) {
        if (strncmp(applied[i], tid, DLC_TITLE_ID_LEN) == 0) {
            return true;
        }
    }
    return false;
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
    };
    out[0] = '\0';
    for (size_t i = 0; i < sizeof(roots) / sizeof(roots[0]); i++) {
        char cand[DLC_PATH_MAX];
        struct stat st;
        int n = snprintf(cand, sizeof(cand), "%s/%s", roots[i], tid);
        if (n > 0 && (size_t)n < sizeof(cand) && stat(cand, &st) == 0 && S_ISDIR(st.st_mode)) {
            snprintf(out, cap, "%s", cand);
            dlc_logf(DLC_LOG_DEBUG, "%s: found DLC root %s", tid, out);
            return;
        }
    }
}

static void scan_active_titles(char applied[][DLC_TITLE_ID_LEN + 1], size_t *applied_count) {
    DIR *d = opendir(USER_APP_ROOT);
    if (!d) {
        dlc_logf(DLC_LOG_DEBUG, "opendir(%s) failed (errno=%d: %s)", USER_APP_ROOT, errno, strerror(errno));
        return;
    }

    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (title_already_applied(applied, *applied_count, ent->d_name)) {
            continue;
        }
        if (is_ps4_title_id(ent->d_name)) {
            dlc_logf(DLC_LOG_DEBUG, "%s: PS4 title stays on Layer 1 native kstuff path", ent->d_name);
            if (*applied_count < MAX_APPLIED_TITLES) {
                memcpy(applied[*applied_count], ent->d_name, DLC_TITLE_ID_LEN);
                applied[*applied_count][DLC_TITLE_ID_LEN] = '\0';
                (*applied_count)++;
            }
            continue;
        }
        if (!is_ps5_title_id(ent->d_name)) {
            continue;
        }

        char app_root[DLC_PATH_MAX];
        char dlc_root[DLC_PATH_MAX];
        snprintf(app_root, sizeof(app_root), "%s/%.9s", USER_APP_ROOT, ent->d_name);
        find_dlc_root_for_title(ent->d_name, dlc_root, sizeof(dlc_root));

        dlc_manifest_t manifest;
        if (dlc_scan_title_dirs(ent->d_name, app_root, dlc_root, DEFAULT_SPRX_DIR, &manifest) != 0) {
            dlc_logf(DLC_LOG_WARN, "%s: title scan failed", ent->d_name);
            continue;
        }

        overlay_plan_t plan;
        if (dlc_build_overlay_plan(&manifest, &plan) != 0) {
            dlc_logf(DLC_LOG_WARN, "%s: failed to build overlay plan", ent->d_name);
            continue;
        }

        dlc_logf(DLC_LOG_DEBUG, "%s: scanned entries=%zu route=%s mounts=%zu",
                 ent->d_name, manifest.count,
                 plan.route == DLC_ROUTE_USERLAND_OVERLAY ? "USERLAND_OVERLAY" : "NATIVE_KSTUFF",
                 plan.mount_count);

        if (plan.route == DLC_ROUTE_USERLAND_OVERLAY) {
            if (dlc_apply_overlay_plan(&manifest, &plan) == 0) {
                dlc_logf(DLC_LOG_INFO, "applied overlay for %s (%zu entries, %zu mounts)",
                         ent->d_name, manifest.count, plan.mount_count);
            } else {
                dlc_logf(DLC_LOG_ERROR, "overlay apply failed for %s (errno=%d: %s)",
                         ent->d_name, errno, strerror(errno));
            }
        }

        if (*applied_count < MAX_APPLIED_TITLES) {
            memcpy(applied[*applied_count], ent->d_name, DLC_TITLE_ID_LEN);
            applied[*applied_count][DLC_TITLE_ID_LEN] = '\0';
            (*applied_count)++;
        }
    }

    closedir(d);
}

int main(void) {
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
    dlc_logf(DLC_LOG_INFO, "watching %s + %s (PS4 CUSA* stays on Layer 1)", USER_APP_ROOT, DATA_DLC_ROOT);
    check_sprx_staging();

    char applied[MAX_APPLIED_TITLES][DLC_TITLE_ID_LEN + 1];
    size_t applied_count = 0;

    while (g_running) {
        scan_active_titles(applied, &applied_count);
        sleep(2);
    }

    dlc_logf(DLC_LOG_INFO, "exiting cleanly");
    dlc_log_shutdown();
    return 0;
}
