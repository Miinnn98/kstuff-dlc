// layer2_dlc_daemon/src/dlc_scanner.c — Title & DLC filesystem scanner

#include "dlc_scanner.h"
#include "dlc_log.h"
#include "entitlement_scan.h"
#include "ini_gen.h"
#include "param_json.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static bool dir_exists(const char *path) {
    struct stat st;
    return path && path[0] != '\0' && stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static bool file_exists(const char *path) {
    struct stat st;
    return path && path[0] != '\0' && stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static bool is_ps5_self_magic(const char *path) {
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        return false;
    }
    uint8_t hdr[4] = {0};
    size_t n = fread(hdr, 1, sizeof(hdr), fp);
    fclose(fp);
    /* PS4/PS5 signed SELF magic: 4F 15 3D 1D */
    return n == 4 && hdr[0] == 0x4f && hdr[1] == 0x15 && hdr[2] == 0x3d && hdr[3] == 0x1d;
}

static void inspect_param_json(const char *app_root, const char *expected_tid) {
    char pjson[DLC_PATH_MAX];
    if (snprintf(pjson, sizeof(pjson), "%s/sce_sys/param.json", app_root) >= (int)sizeof(pjson)) {
        return;
    }
    FILE *fp = fopen(pjson, "rb");
    if (!fp) {
        dlc_logf(DLC_LOG_DEBUG, "%s: param.json not present at %s (errno=%d)",
                 expected_tid, pjson, errno);
        return;
    }
    char *buf = malloc(8192);
    if (!buf) {
        fclose(fp);
        return;
    }
    size_t n = fread(buf, 1, 8191, fp);
    fclose(fp);
    buf[n] = '\0';

    char parsed_tid[32] = {0};
    char parsed_cid[64] = {0};
    if (dlc_parse_param_json(buf, n, parsed_tid, sizeof(parsed_tid), parsed_cid, sizeof(parsed_cid)) != 0) {
        dlc_logf(DLC_LOG_WARN, "%s: failed to parse titleId from %s", expected_tid, pjson);
        free(buf);
        return;
    }
    free(buf);
    dlc_logf(DLC_LOG_DEBUG, "%s: param.json titleId=%s contentId=%s",
             expected_tid, parsed_tid, parsed_cid[0] ? parsed_cid : "(none)");
    if (strncmp(parsed_tid, expected_tid, DLC_TITLE_ID_LEN) != 0) {
        dlc_logf(DLC_LOG_WARN, "%s: param.json titleId mismatch (%s != %s)",
                 expected_tid, parsed_tid, expected_tid);
    }
}

int dlc_scan_file_for_ids(const char *path, dlc_manifest_t *manifest) {
    if (!path || !manifest) {
        return -1;
    }
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        return -1;
    }

    enum { CHUNK = 65536, OVERLAP = DLC_CONTENT_ID_LEN };
    uint8_t *buf = malloc(CHUNK + OVERLAP);
    if (!buf) {
        fclose(fp);
        return -1;
    }
    size_t carry = 0;
    int total_added = 0;

    for (;;) {
        size_t n = fread(buf + carry, 1, CHUNK, fp);
        if (n == 0) {
            break;
        }
        size_t total = carry + n;
        int added = dlc_scan_buffer_for_ids(buf, total, manifest->title_id, manifest);
        if (added > 0) {
            total_added += added;
        }
        if (total >= OVERLAP) {
            memmove(buf, buf + total - OVERLAP, OVERLAP);
            carry = OVERLAP;
        } else {
            carry = total;
        }
    }

    free(buf);
    fclose(fp);
    return total_added;
}

static void load_presets_from_dir(const char *dir, dlc_manifest_t *manifest) {
    if (!dir || dir[0] == '\0') {
        return;
    }
    char preset_ini[DLC_PATH_MAX];
    if (snprintf(preset_ini, sizeof(preset_ini), "%.*s/dlc_emu.ini", DLC_PATH_MAX - 16, dir) < (int)sizeof(preset_ini) &&
        file_exists(preset_ini)) {
        int loaded = dlc_load_ini_presets(preset_ini, manifest);
        dlc_logf(DLC_LOG_DEBUG, "%s: loaded %d preset(s) from %s",
                 manifest->title_id, loaded, preset_ini);
    }
}

static void scan_addcont_dirs(const char *dlc_root, dlc_manifest_t *manifest) {
    if (!dir_exists(dlc_root)) {
        return;
    }
    DIR *d = opendir(dlc_root);
    if (!d) {
        return;
    }

    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') {
            continue;
        }
        const size_t name_len = strlen(ent->d_name);
        const bool is_cid = (name_len == DLC_CONTENT_ID_LEN) && dlc_is_valid_content_id(ent->d_name);
        if (strncmp(ent->d_name, "addcont", 7) != 0 && !is_cid) {
            continue;
        }

        char sub_path[DLC_PATH_MAX];
        int n = snprintf(sub_path, sizeof(sub_path), "%s/%s", dlc_root, ent->d_name);
        if (n < 0 || (size_t)n >= sizeof(sub_path) || !dir_exists(sub_path)) {
            continue;
        }

        dlc_entry_t entry;
        memset(&entry, 0, sizeof(entry));
        if (is_cid) {
            memcpy(entry.content_id, ent->d_name, DLC_CONTENT_ID_LEN);
            entry.content_id[DLC_CONTENT_ID_LEN] = '\0';
            memcpy(entry.entitlement_id, ent->d_name + 20, DLC_ENTITLEMENT_LEN);
            entry.entitlement_id[DLC_ENTITLEMENT_LEN] = '\0';
        } else {
            /* Synthesize deterministic content ID for numbered addcont* folders */
            unsigned idx = (unsigned)(manifest->count % 1000000000U);
            snprintf(entry.content_id, sizeof(entry.content_id),
                     "IV0000-%.9s_00-ADDCONT%09u",
                     manifest->title_id, idx);
            snprintf(entry.entitlement_id, sizeof(entry.entitlement_id),
                     "ADDCONT%09u", idx);
        }
        snprintf(entry.mount_dir, sizeof(entry.mount_dir), "%s", sub_path);
        entry.format = DLC_FMT_FOLDER_OVERLAY;
        entry.is_consumable = false;
        if (dlc_manifest_add_entry(manifest, &entry) == 0) {
            dlc_logf(DLC_LOG_DEBUG, "%s: addcont folder -> %s (%s)",
                     manifest->title_id, entry.content_id, sub_path);
        }
    }

    closedir(d);
}

int dlc_scan_title_dirs(const char *title_id,
                        const char *app_root,
                        const char *dlc_root,
                        const char *sprx_dir,
                        dlc_manifest_t *manifest) {
    if (!title_id || title_id[0] == '\0' || !manifest) {
        return -1;
    }

    memset(manifest, 0, sizeof(*manifest));
    snprintf(manifest->title_id, sizeof(manifest->title_id), "%.9s", title_id);
    if (app_root) {
        snprintf(manifest->game_root, sizeof(manifest->game_root), "%s", app_root);
    }
    if (sprx_dir && dir_exists(sprx_dir)) {
        snprintf(manifest->dlc_emu_sprx_dir, sizeof(manifest->dlc_emu_sprx_dir), "%s", sprx_dir);
    }

    /* Load manual user presets BEFORE scanning eboot.bin/addcont* so PSCONS/custom labels win. */
    load_presets_from_dir(dlc_root, manifest);
    load_presets_from_dir(app_root, manifest);

    if (app_root && app_root[0] != '\0') {
        inspect_param_json(app_root, manifest->title_id);

        char fakelib[DLC_PATH_MAX];
        if (snprintf(fakelib, sizeof(fakelib), "%s/fakelib", app_root) < (int)sizeof(fakelib) &&
            dir_exists(fakelib)) {
            snprintf(manifest->fakelib_dir, sizeof(manifest->fakelib_dir), "%s", fakelib);
            dlc_logf(DLC_LOG_DEBUG, "%s: preserved backport fakelib %s",
                     manifest->title_id, manifest->fakelib_dir);
        }

        char eboot[DLC_PATH_MAX];
        if (snprintf(eboot, sizeof(eboot), "%s/eboot.bin", app_root) < (int)sizeof(eboot) &&
            file_exists(eboot)) {
            bool encrypted_self = is_ps5_self_magic(eboot);
            int found = dlc_scan_file_for_ids(eboot, manifest);
            dlc_logf(DLC_LOG_DEBUG, "%s: scanned %s (encrypted_self=%d) -> %d Content ID(s)",
                     manifest->title_id, eboot, encrypted_self ? 1 : 0, found);
        }
    }

    if (dlc_root && dlc_root[0] != '\0') {
        scan_addcont_dirs(dlc_root, manifest);
    }

    return 0;
}
