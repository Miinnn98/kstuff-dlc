// layer2_dlc_daemon/include/dlc_scanner.h — Title & DLC filesystem scanner
#pragma once

#include "dlc_types.h"

/*
 * Populate `manifest` for `title_id` by inspecting:
 *  - `<app_root>/fakelib` (preserves backport fakelib if present)
 *  - `<app_root>/eboot.bin` (scans embedded Content IDs)
 *  - `<dlc_root>/addcont*` subdirectories and `dlc_emu.ini` presets
 * Returns 0 on success, -1 on invalid args.
 */
int dlc_scan_title_dirs(const char *title_id,
                        const char *app_root,
                        const char *dlc_root,
                        const char *sprx_dir,
                        dlc_manifest_t *manifest);

/*
 * Scan a file on disk for 36-char PlayStation Content IDs belonging to `manifest->title_id`.
 * Reads in bounded chunks so large binaries do not allocate huge heap buffers.
 * Returns count of new entries added, or -1 on error.
 */
int dlc_scan_file_for_ids(const char *path, dlc_manifest_t *manifest);
