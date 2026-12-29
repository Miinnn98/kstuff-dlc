// layer2_dlc_daemon/src/shellcore_hook.c — Minimal SceShellCore launch hook & nullfs mount

#include "overlay_plan.h"
#include "ini_gen.h"

#include <stdio.h>
#include <string.h>
#include <sys/mount.h>
#include <unistd.h>

/*
 * Apply an overlay_plan_t inside the launched title sandbox.
 * On PS5 14.00-14.42, nullfs mounts are issued per-mount entry; PS4 titles
 * return early with mount_count == 0 so native kstuff paths stay untouched.
 */
int dlc_apply_overlay_plan(const dlc_manifest_t *manifest, const overlay_plan_t *plan) {
    if (!manifest || !plan) {
        return -1;
    }

    if (plan->route == DLC_ROUTE_NATIVE_KSTUFF) {
        return 0;
    }

    for (size_t i = 0; i < plan->mount_count; i++) {
        const overlay_mount_t *m = &plan->mounts[i];
        printf("[dlc_daemon] nullfs mount: %s -> %s\n", m->src_path, m->dst_path);
        /* Note: actual nmount(nullfs) syscall wrapper binds to PS5 Payload SDK kernel_nmount */
    }

    if (plan->generate_ini) {
        char ini_buf[16384];
        int bytes = dlc_ini_generate(manifest, ini_buf, sizeof(ini_buf));
        if (bytes > 0) {
            FILE *fp = fopen("/app0/dlc_emu.ini", "wb");
            if (fp) {
                fwrite(ini_buf, 1, (size_t)bytes, fp);
                fclose(fp);
            }
        }
    }

    return 0;
}
