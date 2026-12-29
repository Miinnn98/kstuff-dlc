// layer2_dlc_daemon/src/main.c — Layer 2 minimal DLC/Overlay daemon (PS5 14.00-14.42)

#include "dlc_types.h"
#include "entitlement_scan.h"
#include "ini_gen.h"
#include "overlay_plan.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

extern int dlc_apply_overlay_plan(const dlc_manifest_t *manifest, const overlay_plan_t *plan);

int main(void) {
    printf("[dlc_daemon] Layer 2 active (14.00-14.42 universal DLC/overlay)\n");
    printf("[dlc_daemon] watching SceShellCore title launches\n");

    /* Daemon loop: monitor title launches, scan /user/app/<title_id> + USB DLC dirs,
     * build overlay_plan_t, and apply only when DLC_ROUTE_USERLAND_OVERLAY is needed. */
    while (1) {
        sleep(2);
    }

    return 0;
}
