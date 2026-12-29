// layer2_dlc_daemon/include/entitlement_scan.h — Content ID & entitlement scanner
#pragma once

#include "dlc_types.h"

/*
 * Validate whether `s` (length 36) is a PlayStation Content ID:
 *   XXYYYY-ZZZZNNNNN_00-LLLLLLLLLLLLLLLL
 * where X=region(A-Z), Y=digits, Z=letters, N=digits, L=16 alnum/underscore.
 */
bool dlc_is_valid_content_id(const char *s);

/*
 * Scan an arbitrary binary buffer (e.g. eboot.bin, param.json, ac.pkg header)
 * for 36-char Content IDs matching `title_id` (or any title if `title_id` is NULL/empty).
 * Extracted entries are added to `manifest` as DLC_FMT_ENTITLEMENT_ONLY.
 * Returns number of new entries added, or -1 on invalid args.
 */
int dlc_scan_buffer_for_ids(const uint8_t *buf, size_t len, const char *title_id, dlc_manifest_t *manifest);
