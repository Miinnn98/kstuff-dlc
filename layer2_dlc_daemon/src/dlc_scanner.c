// layer2_dlc_daemon/src/dlc_scanner.c — Title & DLC filesystem scanner

#include "dlc_scanner.h"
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
        if (strncmp(ent->d_name, "addcont", 7) != 0 &&
            !dlc_is_valid_content_id(ent->d_name)) {
            continue;
        }

        char sub_path[DLC_PATH_MAX];
        int n = snprintf(sub_path, sizeof(sub_path), "%s/%s", dlc_root, ent->d_name);
        if (n < 0 || (size_t)n >= sizeof(sub_path) || !dir_exists(sub_path)) {
            continue;
        }

        dlc_entry_t entry;
        memset(&entry, 0, sizeof(entry));
        if (dlc_is_valid_content_id(ent->d_name)) {
            snprintf(entry.content_id, sizeof(entry.content_id), "%s", ent->d_name);
            snprintf(entry.entitlement_id, sizeof(entry.entitlement_id), "%s", ent->d_name + 20);
        } else {
            /* Synthesize deterministic content ID for numbered addcont* folders */
            snprintf(entry.content_id, sizeof(entry.content_id),
                     "IV0000-%.9s_00-ADDCONT%09zu",
                     manifest->title_id, manifest->count);
            snprintf(entry.entitlement_id, sizeof(entry.entitlement_id),
                     "ADDCONT%09zu", manifest->count);
        }
        snprintf(entry.mount_dir, sizeof(entry.mount_dir), "%s", sub_path);
        entry.format = DLC_FMT_FOLDER_OVERLAY;
        entry.is_consumable = false;
        (void)dlc_manifest_add_entry(manifest, &entry);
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
    snprintf(manifest->title_id, sizeof(manifest->title_id), "%s", title_id);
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
        }

        char eboot[DLC_PATH_MAX];
        if (snprintf(eboot, sizeof(eboot), "%s/eboot.bin", app_root) < (int)sizeof(eboot) &&
            file_exists(eboot)) {
            (void)dlc_scan_file_for_ids(eboot, manifest);
        }
    }

    if (dlc_root && dlc_root[0] != '\0') {
        scan_addcont_dirs(dlc_root, manifest);
    }

    return 0;
}
