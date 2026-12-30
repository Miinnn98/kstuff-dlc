// layer2_dlc_daemon/src/entitlement_scan.c — Content ID & entitlement scanner

#include "entitlement_scan.h"
#include "ini_gen.h"

#include <ctype.h>
#include <string.h>

static bool is_upper(char c) {
    return c >= 'A' && c <= 'Z';
}

static bool is_digit(char c) {
    return c >= '0' && c <= '9';
}

static bool is_label_char(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
}

bool dlc_is_valid_content_id(const char *s) {
    if (!s) {
        return false;
    }
    /* Format: XXYYYY-ZZZZNNNNN_00-LLLLLLLLLLLLLLLL (36 chars) */
    if (!is_upper(s[0]) || !is_upper(s[1])) {
        return false;
    }
    for (int i = 2; i < 6; i++) {
        if (!is_digit(s[i])) {
            return false;
        }
    }
    if (s[6] != '-') {
        return false;
    }
    for (int i = 7; i < 11; i++) {
        if (!is_upper(s[i])) {
            return false;
        }
    }
    for (int i = 11; i < 16; i++) {
        if (!is_digit(s[i])) {
            return false;
        }
    }
    if (s[16] != '_' || !is_digit(s[17]) || !is_digit(s[18]) || s[19] != '-') {
        return false;
    }
    for (int i = 20; i < 36; i++) {
        if (!is_label_char(s[i])) {
            return false;
        }
    }
    return true;
}

int dlc_scan_buffer_for_ids(const uint8_t *buf, size_t len, const char *title_id, dlc_manifest_t *manifest) {
    if (!buf || !manifest || len < DLC_CONTENT_ID_LEN) {
        return -1;
    }

    int added = 0;
    const size_t limit = len - DLC_CONTENT_ID_LEN;

    for (size_t i = 0; i <= limit; ) {
        const uint8_t *dash = memchr(buf + i + 6, '-', limit - i + 1);
        if (!dash) {
            break;
        }
        i = (size_t)(dash - buf) - 6;
        const char *cand = (const char *)(buf + i);
        if (cand[16] != '_' || cand[19] != '-' || !dlc_is_valid_content_id(cand)) {
            i++;
            continue;
        }
        /* Ensure boundary: not immediately preceded or followed by an alnum label char */
        if (i > 0 && is_label_char((char)buf[i - 1])) {
            i++;
            continue;
        }
        if (i + DLC_CONTENT_ID_LEN < len && is_label_char((char)buf[i + DLC_CONTENT_ID_LEN])) {
            i++;
            continue;
        }
        if (title_id && title_id[0] != '\0') {
            if (strncmp(cand + 7, title_id, DLC_TITLE_ID_LEN) != 0) {
                i++;
                continue;
            }
        }

        dlc_entry_t entry;
        memset(&entry, 0, sizeof(entry));
        memcpy(entry.content_id, cand, DLC_CONTENT_ID_LEN);
        entry.content_id[DLC_CONTENT_ID_LEN] = '\0';
        memcpy(entry.entitlement_id, cand + 20, DLC_ENTITLEMENT_LEN);
        entry.entitlement_id[DLC_ENTITLEMENT_LEN] = '\0';
        entry.format = DLC_FMT_ENTITLEMENT_ONLY;
        entry.is_consumable = false;

        if (dlc_manifest_add_entry(manifest, &entry) == 0) {
            added++;
        }
        i += DLC_CONTENT_ID_LEN;
    }

    return added;
}
