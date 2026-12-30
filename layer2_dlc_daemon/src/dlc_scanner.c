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
#include <unistd.h>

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
    char candidates[4][DLC_PATH_MAX + 64];
    size_t cand_count = 0;

    if (app_root && app_root[0] != '\0') {
        snprintf(candidates[cand_count++], sizeof(candidates[0]), "%s/sce_sys/param.json", app_root);
    }
    snprintf(candidates[cand_count++], sizeof(candidates[0]), "/user/app/%s/sce_sys/param.json", expected_tid);
    snprintf(candidates[cand_count++], sizeof(candidates[0]), "/system_data/priv/appmeta/%s/param.json", expected_tid);
    snprintf(candidates[cand_count++], sizeof(candidates[0]), "/data/homebrew/%s/sce_sys/param.json", expected_tid);

    FILE *fp = NULL;
    const char *opened_path = NULL;
    int last_errno = 0;
    for (size_t i = 0; i < cand_count; i++) {
        fp = fopen(candidates[i], "rb");
        if (fp) {
            opened_path = candidates[i];
            break;
        }
        last_errno = errno;
    }
    if (!fp) {
        dlc_logf(DLC_LOG_DEBUG, "%s: param.json not present in app0/user/appmeta/homebrew (errno=%d)",
                 expected_tid, last_errno);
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
        dlc_logf(DLC_LOG_WARN, "%s: failed to parse titleId from %s", expected_tid, opened_path);
        free(buf);
        return;
    }
    free(buf);
    dlc_logf(DLC_LOG_DEBUG, "%s: param.json (%s) titleId=%s contentId=%s",
             expected_tid, opened_path, parsed_tid, parsed_cid[0] ? parsed_cid : "(none)");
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

    enum { FAST_CHUNK = 1048576, FALLBACK_CHUNK = 65536, OVERLAP = DLC_CONTENT_ID_LEN };
    size_t chunk = FAST_CHUNK;
    uint8_t *buf = malloc(chunk + OVERLAP);
    if (!buf) {
        chunk = FALLBACK_CHUNK;
        buf = malloc(chunk + OVERLAP);
    }
    if (!buf) {
        fclose(fp);
        return -1;
    }
    size_t carry = 0;
    int total_added = 0;

    for (;;) {
        if (manifest->count >= DLC_MAX_ENTRIES) {
            break;
        }
        size_t n = fread(buf + carry, 1, chunk, fp);
        if (n == 0) {
            break;
        }
        size_t total = carry + n;
        int added = dlc_scan_buffer_for_ids(buf, total, manifest->title_id, manifest);
        if (added > 0) {
            total_added += added;
        }
        if (n < chunk) {
            break;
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

static uint16_t load_le16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint64_t load_le64(const uint8_t *p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) {
        v |= ((uint64_t)p[i]) << (8 * i);
    }
    return v;
}

static bool read_exact_at(FILE *fp, uint64_t off, uint8_t *buf, size_t len) {
    if (!fp || !buf || off > (uint64_t)INT64_MAX - len) {
        return false;
    }
    if (fseeko(fp, (off_t)off, SEEK_SET) != 0) {
        return false;
    }
    return fread(buf, 1, len, fp) == len;
}

const char *dlc_pkg_kind_name(dlc_pkg_kind_t kind) {
    switch (kind) {
        case DLC_PKG_PS4_CNT:
            return "ps4_cnt";
        case DLC_PKG_PS5_DEBUG_PLAIN:
            return "ps5_debug_plain";
        case DLC_PKG_PS5_DEBUG_AES_XTS:
            return "ps5_debug_aes_xts";
        case DLC_PKG_PS5_RETAIL_ENCRYPTED:
            return "ps5_retail_encrypted";
        default:
            return "unknown";
    }
}

int dlc_inspect_pkg_header(const char *pkg_path, dlc_pkg_info_t *out) {
    if (!pkg_path || pkg_path[0] == '\0' || !out) {
        return -1;
    }
    memset(out, 0, sizeof(*out));

    FILE *fp = fopen(pkg_path, "rb");
    if (!fp) {
        return -1;
    }

    struct stat st;
    if (fstat(fileno(fp), &st) != 0 || st.st_size < 0x64) {
        fclose(fp);
        return -1;
    }
    const uint64_t file_size = (uint64_t)st.st_size;

    uint8_t fih[0x64];
    if (!read_exact_at(fp, 0, fih, sizeof(fih))) {
        fclose(fp);
        return -1;
    }

    bool is_fih = (memcmp(fih, "\x7f" "FIH", 4) == 0);
    bool is_cnt = (memcmp(fih, "\x7f" "CNT", 4) == 0);
    if (!is_fih && !is_cnt) {
        fclose(fp);
        return -1;
    }

    uint64_t cnt_off = 0;
    if (is_fih) {
        out->fih_signed_byte = fih[5];
        cnt_off = load_le64(fih + 0x58);
        if (cnt_off >= (1ULL << 40) || cnt_off > file_size || file_size - cnt_off < 0x64) {
            fclose(fp);
            return -1;
        }
    }
    out->cnt_offset = cnt_off;

    uint8_t cnt[0x64];
    if (!read_exact_at(fp, cnt_off, cnt, sizeof(cnt)) || memcmp(cnt, "\x7f" "CNT", 4) != 0) {
        fclose(fp);
        return -1;
    }

    char cid[DLC_CONTENT_ID_LEN + 1];
    memcpy(cid, cnt + 0x40, DLC_CONTENT_ID_LEN);
    cid[DLC_CONTENT_ID_LEN] = '\0';
    if (!dlc_is_valid_content_id(cid)) {
        fclose(fp);
        return -1;
    }
    memcpy(out->content_id, cid, DLC_CONTENT_ID_LEN + 1);
    memcpy(out->entitlement_id, cid + 20, DLC_ENTITLEMENT_LEN);
    out->entitlement_id[DLC_ENTITLEMENT_LEN] = '\0';

    if (!is_fih) {
        out->kind = DLC_PKG_PS4_CNT;
        out->outer_pfs_encrypted = false;
        fclose(fp);
        return 0;
    }

    /* Probe standard PS5 outer PFS superblock offsets without decrypting any PFS data. */
    const uint64_t sb_candidates[] = {
        load_le64(fih + 0x20),
        load_le64(fih + 0x28),
        load_le64(fih + 0x18),
        0x10000ULL,
        0x1000ULL,
        0x2000ULL,
        0x4000ULL,
    };
    static const char plain_marker[16] = {
        'P', 'P', 'R', 'P', 'L', 'A', 'I', 'N',
        '-', 'N', 'O', 'A', 'U', 'T', 'H', '!'
    };
    bool is_plain_marker = false;
    uint8_t sb[0x380];

    for (size_t i = 0; i < sizeof(sb_candidates) / sizeof(sb_candidates[0]); i++) {
        uint64_t cand = sb_candidates[i];
        if (cand == 0 || cand == cnt_off || cand > file_size || file_size - cand < sizeof(sb)) {
            continue;
        }
        bool seen = false;
        for (size_t j = 0; j < i; j++) {
            if (sb_candidates[j] == cand) {
                seen = true;
                break;
            }
        }
        if (seen) {
            continue;
        }
        if (!read_exact_at(fp, cand, sb, sizeof(sb))) {
            continue;
        }
        uint64_t ver = load_le64(sb + 0x00);
        uint64_t magic = load_le64(sb + 0x08);
        uint64_t block_sz = load_le64(sb + 0x20);
        if (ver == 2ULL && magic > 0x01332a0aULL && block_sz == 0x10000ULL) {
            out->has_superblock = true;
            out->superblock_offset = cand;
            out->superblock_mode = load_le16(sb + 0x1c);
            if (memcmp(sb + 0x370, plain_marker, sizeof(plain_marker)) == 0) {
                is_plain_marker = true;
            }
            break;
        }
    }

    fclose(fp);

    if (out->fih_signed_byte != 0) {
        out->kind = DLC_PKG_PS5_RETAIL_ENCRYPTED;
        out->outer_pfs_encrypted = true;
    } else if (is_plain_marker) {
        out->kind = DLC_PKG_PS5_DEBUG_PLAIN;
        out->outer_pfs_encrypted = false;
    } else {
        out->kind = DLC_PKG_PS5_DEBUG_AES_XTS;
        out->outer_pfs_encrypted = true;
    }
    return 0;
}

int dlc_scan_user_addcont_dir(const char *title_addcont_dir, dlc_manifest_t *manifest) {
    if (!title_addcont_dir || title_addcont_dir[0] == '\0' || !manifest) {
        return -1;
    }
    if (!dir_exists(title_addcont_dir)) {
        return 0;
    }

    DIR *d = opendir(title_addcont_dir);
    if (!d) {
        return -1;
    }

    int added = 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (manifest->count >= DLC_MAX_ENTRIES) {
            break;
        }
        if (ent->d_name[0] == '.') {
            continue;
        }

        char sub_dir[DLC_PATH_MAX * 2 + 64];
        int sn = snprintf(sub_dir, sizeof(sub_dir), "%s/%s", title_addcont_dir, ent->d_name);
        if (sn <= 0 || (size_t)sn >= sizeof(sub_dir) || !dir_exists(sub_dir)) {
            continue;
        }

        char pkg_path[DLC_PATH_MAX * 2 + 96];
        int pn = snprintf(pkg_path, sizeof(pkg_path), "%s/ac.pkg", sub_dir);
        if (pn > 0 && (size_t)pn < sizeof(pkg_path) && file_exists(pkg_path)) {
            dlc_pkg_info_t info;
            if (dlc_inspect_pkg_header(pkg_path, &info) == 0) {
                if (manifest->title_id[0] != '\0' &&
                    strncmp(info.content_id + 7, manifest->title_id, DLC_TITLE_ID_LEN) != 0) {
                    dlc_logf(DLC_LOG_DEBUG,
                             "%s: skipping addcont pkg %s (mismatched content_id=%s)",
                             manifest->title_id, pkg_path, info.content_id);
                    continue;
                }

                dlc_entry_t entry;
                memset(&entry, 0, sizeof(entry));
                memcpy(entry.content_id, info.content_id, DLC_CONTENT_ID_LEN + 1);
                memcpy(entry.entitlement_id, info.entitlement_id, DLC_ENTITLEMENT_LEN + 1);
                entry.is_consumable = false;

                switch (info.kind) {
                    case DLC_PKG_PS4_CNT:
                        entry.format = DLC_FMT_PS4_FPKG;
                        break;
                    case DLC_PKG_PS5_DEBUG_PLAIN:
                        entry.format = DLC_FMT_PS5_FPKG_PLAIN;
                        break;
                    case DLC_PKG_PS5_DEBUG_AES_XTS:
                        entry.format = DLC_FMT_PS5_FPKG_AES_XTS;
                        break;
                    case DLC_PKG_PS5_RETAIL_ENCRYPTED:
                    default:
                        /* Zero-extraction entitlement fallback: never fail on encrypted outer PFS. */
                        entry.format = DLC_FMT_ENTITLEMENT_ONLY;
                        break;
                }

                int add_rc = dlc_manifest_add_entry(manifest, &entry);
                if (add_rc == 0) {
                    added++;
                }
                dlc_logf(DLC_LOG_DEBUG,
                         "%s: addcont pkg -> %s kind=%s fih_signed=0x%02x sb_mode=0x%04x outer_pfs_enc=%d (%s)",
                         manifest->title_id, info.content_id, dlc_pkg_kind_name(info.kind),
                         (unsigned)info.fih_signed_byte, (unsigned)info.superblock_mode,
                         info.outer_pfs_encrypted ? 1 : 0, pkg_path);
                continue;
            }
            dlc_logf(DLC_LOG_DEBUG,
                     "%s: addcont pkg header unreadable (%s), trying ac.json fallback",
                     manifest->title_id, pkg_path);
        }

        char json_path[DLC_PATH_MAX * 2 + 96];
        int jn = snprintf(json_path, sizeof(json_path), "%s/ac.json", sub_dir);
        if (jn > 0 && (size_t)jn < sizeof(json_path) && file_exists(json_path)) {
            int jadded = dlc_scan_file_for_ids(json_path, manifest);
            if (jadded > 0) {
                added += jadded;
                dlc_logf(DLC_LOG_DEBUG, "%s: addcont ac.json fallback -> +%d Content ID(s) (%s)",
                         manifest->title_id, jadded, json_path);
            }
        }
    }

    closedir(d);
    return added;
}

static bool is_safe_title_id(const char *tid) {
    if (!tid || strlen(tid) != DLC_TITLE_ID_LEN) {
        return false;
    }
    for (size_t i = 0; i < DLC_TITLE_ID_LEN; i++) {
        char c = tid[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) {
            return false;
        }
    }
    return true;
}

static int ensure_dir_rw(const char *path) {
    struct stat st;
    if (stat(path, &st) == 0) {
        return S_ISDIR(st.st_mode) ? 0 : -1;
    }
    if (mkdir(path, 0755) == 0) {
        return 0;
    }
    return (errno == EEXIST && stat(path, &st) == 0 && S_ISDIR(st.st_mode)) ? 0 : -1;
}

static size_t count_regular_files(const char *dir) {
    if (!dir_exists(dir)) {
        return 0;
    }
    DIR *d = opendir(dir);
    if (!d) {
        return 0;
    }
    size_t count = 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.' &&
            (ent->d_name[1] == '\0' || (ent->d_name[1] == '.' && ent->d_name[2] == '\0'))) {
            continue;
        }
        char p[DLC_PATH_MAX * 2 + 64];
        int n = snprintf(p, sizeof(p), "%s/%s", dir, ent->d_name);
        if (n > 0 && (size_t)n < sizeof(p) && file_exists(p)) {
            count++;
        }
    }
    closedir(d);
    return count;
}

static int copy_file_chunked(const char *src, const char *dst, uint8_t *buf, size_t buf_cap) {
    if (!buf || buf_cap == 0) {
        return -1;
    }
    FILE *in = fopen(src, "rb");
    if (!in) {
        return -1;
    }
    FILE *out = fopen(dst, "wb");
    if (!out) {
        fclose(in);
        return -1;
    }

    int status = 0;
    for (;;) {
        size_t nr = fread(buf, 1, buf_cap, in);
        if (nr > 0) {
            if (fwrite(buf, 1, nr, out) != nr) {
                status = -1;
                break;
            }
        }
        if (nr < buf_cap) {
            if (ferror(in)) {
                status = -1;
            }
            break;
        }
    }

    if (fclose(out) != 0) {
        status = -1;
    }
    fclose(in);
    if (status != 0) {
        unlink(dst);
    }
    return status;
}

static int copy_dir_regular_files(const char *src_dir, const char *dst_dir, size_t *copied_out) {
    DIR *d = opendir(src_dir);
    if (!d) {
        return -1;
    }
    enum { COPY_BUF = 262144, COPY_BUF_FALLBACK = 65536 };
    size_t buf_cap = COPY_BUF;
    uint8_t *buf = malloc(buf_cap);
    if (!buf) {
        buf_cap = COPY_BUF_FALLBACK;
        buf = malloc(buf_cap);
    }
    if (!buf) {
        closedir(d);
        return -1;
    }

    size_t copied = 0;
    int status = 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.' &&
            (ent->d_name[1] == '\0' || (ent->d_name[1] == '.' && ent->d_name[2] == '\0'))) {
            continue;
        }
        char src[DLC_PATH_MAX * 2 + 64];
        char dst[DLC_PATH_MAX * 2 + 64];
        int ns = snprintf(src, sizeof(src), "%s/%s", src_dir, ent->d_name);
        if (ns <= 0 || (size_t)ns >= sizeof(src) || !file_exists(src)) {
            continue;
        }
        int nd = snprintf(dst, sizeof(dst), "%s/%s", dst_dir, ent->d_name);
        if (nd <= 0 || (size_t)nd >= sizeof(dst)) {
            status = -1;
            break;
        }
        if (copy_file_chunked(src, dst, buf, buf_cap) != 0) {
            status = -1;
            break;
        }
        copied++;
    }
    free(buf);
    closedir(d);
    if (copied_out) {
        *copied_out = copied;
    }
    return status;
}

static void remove_dir_files(const char *dir) {
    DIR *d = opendir(dir);
    if (!d) {
        return;
    }
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.' &&
            (ent->d_name[1] == '\0' || (ent->d_name[1] == '.' && ent->d_name[2] == '\0'))) {
            continue;
        }
        char p[DLC_PATH_MAX * 2 + 64];
        int n = snprintf(p, sizeof(p), "%s/%s", dir, ent->d_name);
        if (n > 0 && (size_t)n < sizeof(p)) {
            unlink(p);
        }
    }
    closedir(d);
    rmdir(dir);
}

void dlc_cleanup_stage_dir(const char *title_id, const char *stage_root) {
    if (!is_safe_title_id(title_id) || !stage_root || stage_root[0] == '\0') {
        return;
    }
    char tid_dir[DLC_PATH_MAX + 64];
    char sce_mod_dir[DLC_PATH_MAX + 96];
    int tn = snprintf(tid_dir, sizeof(tid_dir), "%s/%.9s", stage_root, title_id);
    if (tn <= 0 || (size_t)tn >= sizeof(tid_dir)) {
        return;
    }
    int sn = snprintf(sce_mod_dir, sizeof(sce_mod_dir), "%s/sce_module", tid_dir);
    if (sn > 0 && (size_t)sn < sizeof(sce_mod_dir)) {
        remove_dir_files(sce_mod_dir);
    }
    rmdir(tid_dir);
}

int dlc_prepare_merged_sce_module(const char *title_id,
                                  const char *app0,
                                  const char *sprx_dir,
                                  const char *stage_root,
                                  char *out_stage_dir,
                                  size_t out_cap) {
    if (!is_safe_title_id(title_id) || !sprx_dir || sprx_dir[0] == '\0' ||
        !stage_root || stage_root[0] == '\0' || !out_stage_dir || out_cap == 0) {
        return -1;
    }
    out_stage_dir[0] = '\0';
    if (!dir_exists(sprx_dir)) {
        return -1;
    }

    char app_sce_mod[DLC_PATH_MAX + 32];
    app_sce_mod[0] = '\0';
    if (app0 && app0[0] != '\0') {
        snprintf(app_sce_mod, sizeof(app_sce_mod), "%s/sce_module", app0);
    }

    /* Zero copies needed when app0/sce_module does not exist or has no regular files. */
    if (app_sce_mod[0] == '\0' || count_regular_files(app_sce_mod) == 0) {
        int n = snprintf(out_stage_dir, out_cap, "%s", sprx_dir);
        return (n > 0 && (size_t)n < out_cap) ? 0 : -1;
    }

    char tid_dir[DLC_PATH_MAX + 64];
    char stage_sce_mod[DLC_PATH_MAX + 96];
    int tn = snprintf(tid_dir, sizeof(tid_dir), "%s/%.9s", stage_root, title_id);
    if (tn <= 0 || (size_t)tn >= sizeof(tid_dir)) {
        return -1;
    }
    int sn = snprintf(stage_sce_mod, sizeof(stage_sce_mod), "%s/sce_module", tid_dir);
    if (sn <= 0 || (size_t)sn >= sizeof(stage_sce_mod) || (size_t)sn >= out_cap) {
        return -1;
    }

    dlc_cleanup_stage_dir(title_id, stage_root);
    if (ensure_dir_rw(stage_root) != 0 ||
        ensure_dir_rw(tid_dir) != 0 ||
        ensure_dir_rw(stage_sce_mod) != 0) {
        dlc_cleanup_stage_dir(title_id, stage_root);
        return -1;
    }

    size_t orig_count = 0;
    size_t sprx_count = 0;
    if (copy_dir_regular_files(app_sce_mod, stage_sce_mod, &orig_count) != 0 ||
        copy_dir_regular_files(sprx_dir, stage_sce_mod, &sprx_count) != 0 ||
        sprx_count == 0) {
        dlc_cleanup_stage_dir(title_id, stage_root);
        return -1;
    }

    int on = snprintf(out_stage_dir, out_cap, "%s", stage_sce_mod);
    if (on <= 0 || (size_t)on >= out_cap) {
        dlc_cleanup_stage_dir(title_id, stage_root);
        return -1;
    }
    dlc_logf(DLC_LOG_DEBUG, "%s: merged %zu original + %zu dlc_emu module(s) in %s",
             title_id, orig_count, sprx_count, stage_sce_mod);
    return 0;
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

    char user_app_dir[64];
    char hb_app_dir[64];
    snprintf(user_app_dir, sizeof(user_app_dir), "/user/app/%.9s", manifest->title_id);
    snprintf(hb_app_dir, sizeof(hb_app_dir), "/data/homebrew/%.9s", manifest->title_id);

    /* Load manual user presets BEFORE scanning eboot.bin/addcont* so PSCONS/custom labels win. */
    load_presets_from_dir(dlc_root, manifest);
    load_presets_from_dir(app_root, manifest);
    if ((!dlc_root || strcmp(dlc_root, user_app_dir) != 0) &&
        (!app_root || strcmp(app_root, user_app_dir) != 0)) {
        load_presets_from_dir(user_app_dir, manifest);
    }
    if ((!dlc_root || strcmp(dlc_root, hb_app_dir) != 0) &&
        (!app_root || strcmp(app_root, hb_app_dir) != 0)) {
        load_presets_from_dir(hb_app_dir, manifest);
    }

    if (app_root && app_root[0] != '\0') {
        inspect_param_json(app_root, manifest->title_id);

        char fakelib[DLC_PATH_MAX];
        int fn = snprintf(fakelib, sizeof(fakelib), "%.*s/fakelib", DLC_PATH_MAX - 16, app_root);
        if (fn > 0 && (size_t)fn < sizeof(manifest->fakelib_dir) && dir_exists(fakelib)) {
            memcpy(manifest->fakelib_dir, fakelib, (size_t)fn + 1);
            dlc_logf(DLC_LOG_DEBUG, "%s: preserved backport fakelib %s",
                     manifest->title_id, manifest->fakelib_dir);
        }

        char eboot[DLC_PATH_MAX];
        int en = snprintf(eboot, sizeof(eboot), "%.*s/eboot.bin", DLC_PATH_MAX - 16, app_root);
        if (en > 0 && (size_t)en < sizeof(eboot) && file_exists(eboot)) {
            if (manifest->dlc_emu_sprx_dir[0] == '\0' &&
                (!dlc_root || dlc_root[0] == '\0') &&
                manifest->count == 0) {
                dlc_logf(DLC_LOG_DEBUG,
                         "%s: skipped eboot.bin scan (no dlc_emu .sprx, no dlc_root, no presets)",
                         manifest->title_id);
            } else {
                bool encrypted_self = is_ps5_self_magic(eboot);
                int found = dlc_scan_file_for_ids(eboot, manifest);
                dlc_logf(DLC_LOG_DEBUG, "%s: scanned %s (encrypted_self=%d) -> %d Content ID(s)",
                         manifest->title_id, eboot, encrypted_self ? 1 : 0, found);
            }
        }
    } else {
        inspect_param_json(NULL, manifest->title_id);
    }

    if (manifest->fakelib_dir[0] == '\0') {
        char ext_fakelib[128];
        snprintf(ext_fakelib, sizeof(ext_fakelib), "%s/fakelib", user_app_dir);
        if (dir_exists(ext_fakelib)) {
            snprintf(manifest->fakelib_dir, sizeof(manifest->fakelib_dir), "%s", ext_fakelib);
            dlc_logf(DLC_LOG_DEBUG, "%s: found external fakelib %s",
                     manifest->title_id, manifest->fakelib_dir);
        } else {
            snprintf(ext_fakelib, sizeof(ext_fakelib), "%s/fakelib", hb_app_dir);
            if (dir_exists(ext_fakelib)) {
                snprintf(manifest->fakelib_dir, sizeof(manifest->fakelib_dir), "%s", ext_fakelib);
                dlc_logf(DLC_LOG_DEBUG, "%s: found external fakelib %s",
                         manifest->title_id, manifest->fakelib_dir);
            }
        }
    }

    if (dlc_root && dlc_root[0] != '\0') {
        scan_addcont_dirs(dlc_root, manifest);
    }

    /* When dlc_emu .sprx modules are staged, inspect installed /user/addcont/<TITLE_ID>
     * packages using zero-extraction header parsing (\x7fFIH + \x7fCNT+0x40 / ac.json). */
    if (manifest->dlc_emu_sprx_dir[0] != '\0' && is_safe_title_id(manifest->title_id)) {
        static const char *const addcont_roots[] = {
            "/user/addcont",
            "/mnt/ext0/user/addcont",
            "/mnt/ext1/user/addcont",
        };
        for (size_t i = 0; i < sizeof(addcont_roots) / sizeof(addcont_roots[0]); i++) {
            char ac_title_dir[128];
            int an = snprintf(ac_title_dir, sizeof(ac_title_dir), "%s/%.9s",
                              addcont_roots[i], manifest->title_id);
            if (an > 0 && (size_t)an < sizeof(ac_title_dir)) {
                (void)dlc_scan_user_addcont_dir(ac_title_dir, manifest);
            }
        }
    }

    return 0;
}
