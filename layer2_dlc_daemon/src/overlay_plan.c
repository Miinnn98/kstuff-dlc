// layer2_dlc_daemon/src/overlay_plan.c — nullfs sandbox /app0 overlay planner

#include "overlay_plan.h"
#include "dlc_log.h"

#include <stdio.h>
#include <string.h>

dlc_route_t dlc_route_for_format(dlc_format_t fmt) {
    switch (fmt) {
        case DLC_FMT_PS4_FPKG:
        case DLC_FMT_PS5_FPKG_PLAIN:
        case DLC_FMT_PS5_FPKG_AES_XTS:
            return DLC_ROUTE_NATIVE_KSTUFF;
        case DLC_FMT_FOLDER_OVERLAY:
        case DLC_FMT_ENTITLEMENT_ONLY:
            return DLC_ROUTE_USERLAND_OVERLAY;
        default:
            return DLC_ROUTE_NATIVE_KSTUFF;
    }
}

static int push_mount(overlay_plan_t *plan, const char *src, const char *dst, bool ro) {
    if (plan->mount_count >= OVERLAY_MAX_MOUNTS) {
        return -1;
    }
    overlay_mount_t *m = &plan->mounts[plan->mount_count];
    snprintf(m->src_path, sizeof(m->src_path), "%s", src);
    snprintf(m->dst_path, sizeof(m->dst_path), "%s", dst);
    m->read_only = ro;
    plan->mount_count++;
    return 0;
}

int dlc_build_overlay_plan(const dlc_manifest_t *manifest, overlay_plan_t *plan) {
    if (!manifest || !plan) {
        return -1;
    }

    memset(plan, 0, sizeof(*plan));
    plan->route = DLC_ROUTE_NATIVE_KSTUFF;

    /* Keep PS4 titles (CUSA*) strictly on Layer 1 native kstuff mount paths. */
    if (strncmp(manifest->title_id, "CUSA", 4) == 0) {
        return 0;
    }

    bool needs_overlay = false;
    for (size_t i = 0; i < manifest->count; i++) {
        if (dlc_route_for_format(manifest->entries[i].format) == DLC_ROUTE_USERLAND_OVERLAY) {
            needs_overlay = true;
            break;
        }
    }

    if (!needs_overlay) {
        return 0;
    }

    const char *app0 = (manifest->sandbox_app0[0] != '\0') ? manifest->sandbox_app0 : "/app0";
    plan->route = DLC_ROUTE_USERLAND_OVERLAY;
    plan->inject_dlc_emu_sprx = true;
    plan->generate_ini = true;

    /* Preserve backport fakelib first (skip redundant self-mount if already inside app0),
     * then layer dlc_emu .sprx into <app0>/sce_module. */
    if (manifest->fakelib_dir[0] != '\0') {
        char dst[DLC_PATH_MAX + 16];
        int n = snprintf(dst, sizeof(dst), "%s/fakelib", app0);
        if (n > 0 && (size_t)n < DLC_PATH_MAX && strcmp(manifest->fakelib_dir, dst) != 0) {
            if (push_mount(plan, manifest->fakelib_dir, dst, true) < 0) {
                return -1;
            }
        }
    }

    if (manifest->dlc_emu_sprx_dir[0] != '\0') {
        char dst[DLC_PATH_MAX + 16];
        int n = snprintf(dst, sizeof(dst), "%s/sce_module", app0);
        if (n > 0 && (size_t)n < DLC_PATH_MAX) {
            if (push_mount(plan, manifest->dlc_emu_sprx_dir, dst, true) < 0) {
                return -1;
            }
        }
    }

    size_t addcont_idx = 0;
    for (size_t i = 0; i < manifest->count; i++) {
        const dlc_entry_t *e = &manifest->entries[i];
        if (e->format == DLC_FMT_FOLDER_OVERLAY && e->mount_dir[0] != '\0') {
            char dst[DLC_PATH_MAX + 32];
            int n = snprintf(dst, sizeof(dst), "%s/addcont%zu", app0, addcont_idx);
            if (n > 0 && (size_t)n < DLC_PATH_MAX) {
                if (push_mount(plan, e->mount_dir, dst, true) < 0) {
                    dlc_logf(DLC_LOG_WARN, "%s: mount limit (%d) reached; remaining addcont folders skipped",
                             manifest->title_id, OVERLAY_MAX_MOUNTS);
                    break;
                }
                addcont_idx++;
            }
        }
    }

    return 0;
}
