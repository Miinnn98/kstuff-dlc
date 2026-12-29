// layer2_dlc_daemon/include/overlay_plan.h — nullfs /app0 overlay planner
#pragma once

#include "dlc_types.h"

#define OVERLAY_MAX_MOUNTS 16

typedef struct {
    char src_path[DLC_PATH_MAX];
    char dst_path[DLC_PATH_MAX];
    bool read_only;
} overlay_mount_t;

typedef struct {
    dlc_route_t route;
    overlay_mount_t mounts[OVERLAY_MAX_MOUNTS];
    size_t mount_count;
    bool inject_dlc_emu_sprx;
    bool generate_ini;
} overlay_plan_t;

/*
 * Decide routing for a single DLC format.
 * PS4 FPKG, PS5 FPKG plaintext, and PS5 FPKG AES-XTS route to Layer 1 (native kstuff).
 * Folder overlays and entitlement-only unlockers route to Layer 2 (userland overlay).
 */
dlc_route_t dlc_route_for_format(dlc_format_t fmt);

/*
 * Build the /app0 nullfs mount plan for a game launch.
 * Explicitly preserves PS4 titles (CUSA*) on native kstuff mount paths.
 * Merges existing backport fakelib + dlc_emu 3 .sprx + addcont* folders.
 */
int dlc_build_overlay_plan(const dlc_manifest_t *manifest, overlay_plan_t *plan);
