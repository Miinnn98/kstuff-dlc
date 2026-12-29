// layer2_dlc_daemon/include/ini_gen.h — dlc_emu.ini generator, deduplicator & preset loader
#pragma once

#include "dlc_types.h"

/*
 * Generate a dlc_emu.ini buffer from `manifest`.
 * Only entries routed to DLC_ROUTE_USERLAND_OVERLAY are emitted.
 * Duplicate content IDs are skipped (first wins).
 * Returns bytes written (excluding NUL) or -1 on buffer overflow / invalid args.
 */
int dlc_ini_generate(const dlc_manifest_t *manifest, char *out_buf, size_t out_cap);

/*
 * Add an entry to `manifest` if not already present (deduplicated by content_id).
 * Returns 0 on add, 1 if duplicate skipped, -1 if manifest is full or invalid.
 */
int dlc_manifest_add_entry(dlc_manifest_t *manifest, const dlc_entry_t *entry);

/*
 * Parse existing `dlc_emu.ini` presets (including PSCONS / custom entitlement labels)
 * from `ini_path` and append valid entries into `manifest` before auto-scan.
 * Returns count of entries added, or -1 if file could not be opened.
 */
int dlc_load_ini_presets(const char *ini_path, dlc_manifest_t *manifest);
