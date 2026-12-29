// layer2_dlc_daemon/src/main.c — Layer 2 minimal DLC/Overlay daemon (PS5 14.00-14.42)

#include "dlc_scanner.h"
#include "dlc_types.h"
#include "overlay_plan.h"
#include "param_json.h"
#include "shellcore_hook.h"

#include <dirent.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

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

static bool title_already_applied(const char applied[][DLC_TITLE_ID_LEN + 1], size_t count, const char *tid) {
    for (size_t i = 0; i < count; i++) {
        if (strncmp(applied[i], tid, DLC_TITLE_ID_LEN) == 0) {
            return true;
        }
    }
    return false;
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
            return;
        }
    }
}

static void scan_active_titles(char applied[][DLC_TITLE_ID_LEN + 1], size_t *applied_count) {
    DIR *d = opendir(USER_APP_ROOT);
    if (!d) {
        return;
    }

    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (!is_ps5_title_id(ent->d_name)) {
            continue;
        }
        if (title_already_applied(applied, *applied_count, ent->d_name)) {
            continue;
        }

        char app_root[DLC_PATH_MAX];
        char dlc_root[DLC_PATH_MAX];
        snprintf(app_root, sizeof(app_root), "%s/%.9s", USER_APP_ROOT, ent->d_name);
        find_dlc_root_for_title(ent->d_name, dlc_root, sizeof(dlc_root));

        dlc_manifest_t manifest;
        if (dlc_scan_title_dirs(ent->d_name, app_root, dlc_root, DEFAULT_SPRX_DIR, &manifest) != 0) {
            continue;
        }

        overlay_plan_t plan;
        if (dlc_build_overlay_plan(&manifest, &plan) != 0) {
            continue;
        }

        if (plan.route == DLC_ROUTE_USERLAND_OVERLAY) {
            if (dlc_apply_overlay_plan(&manifest, &plan) == 0) {
                printf("[dlc_daemon] applied overlay for %s (%zu entries, %zu mounts)\n",
                       ent->d_name, manifest.count, plan.mount_count);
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

    printf("[dlc_daemon] Layer 2 active (14.00-14.42 universal DLC/overlay)\n");
    printf("[dlc_daemon] watching %s + %s (PS4 CUSA* stays on Layer 1)\n", USER_APP_ROOT, DATA_DLC_ROOT);

    char applied[MAX_APPLIED_TITLES][DLC_TITLE_ID_LEN + 1];
    size_t applied_count = 0;

    while (g_running) {
        scan_active_titles(applied, &applied_count);
        sleep(2);
    }

    printf("[dlc_daemon] exiting cleanly\n");
    return 0;
}
