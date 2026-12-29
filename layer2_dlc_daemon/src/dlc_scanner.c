// layer2_dlc_daemon/src/dlc_scanner.c — Title & DLC filesystem scanner

#include "dlc_scanner.h"
#include "dlc_log.h"
#include "entitlement_scan.h"
#include "ini_gen.h"

#include <dirent.h>
#include <stdio.h>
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

int dlc_scan_file_for_ids(const char *path, dlc_manifest_t *manifest) {
    if (!path || !manifest) {
        return -1;
    }
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        return -1;
    }

    enum { CHUNK = 65536, OVERLAP = DLC_CONTENT_ID_LEN };
    uint8_t buf[CHUNK + OVERLAP];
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

    fclose(fp);
    return total_added;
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

    if (app_root && app_root[0] != '\0') {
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
            int found = dlc_scan_file_for_ids(eboot, manifest);
            dlc_logf(DLC_LOG_DEBUG, "%s: scanned %s -> %d Content ID(s)",
                     manifest->title_id, eboot, found);
        }
    }

    if (dlc_root && dlc_root[0] != '\0') {
        scan_addcont_dirs(dlc_root, manifest);
    }

    return 0;
}
