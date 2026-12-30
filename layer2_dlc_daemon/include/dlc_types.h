// layer2_dlc_daemon/include/dlc_types.h — Core types for universal DLC routing (PS5 14.00-14.42)
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DLC_MAX_ENTRIES        256
#define DLC_CONTENT_ID_LEN     36
#define DLC_ENTITLEMENT_LEN    16
#define DLC_TITLE_ID_LEN       9
#define DLC_PATH_MAX           512

typedef enum {
    DLC_FMT_UNKNOWN = 0,
    DLC_FMT_PS4_FPKG,           /* CUSA* / ac.pkg -> Layer 1 native kstuff */
    DLC_FMT_PS5_FPKG_PLAIN,     /* PPRPLAIN-NOAUTH! -> Layer 1 native A53 */
    DLC_FMT_PS5_FPKG_AES_XTS,   /* Encrypted FPKG passcode 00..00 -> Layer 1 A53 hook */
    DLC_FMT_FOLDER_OVERLAY,     /* Dumps / folders / .ffpkg / .exfat -> Layer 2 nullfs + dlc_emu */
    DLC_FMT_ENTITLEMENT_ONLY,   /* PSAL / PSCONS unlocker -> Layer 2 dlc_emu.ini */
} dlc_format_t;

typedef enum {
    DLC_ROUTE_NATIVE_KSTUFF = 0, /* Handled by Layer 1 (0 GB extra, no userland overlay) */
    DLC_ROUTE_USERLAND_OVERLAY,  /* Handled by Layer 2 (nullfs app0 + dlc_emu.sprx + dlc_emu.ini) */
} dlc_route_t;

typedef enum {
    DLC_PKG_UNKNOWN = 0,
    DLC_PKG_PS4_CNT,              /* Legacy / PS4 \x7fCNT package at offset 0 */
    DLC_PKG_PS5_DEBUG_PLAIN,      /* PS5 \x7fFIH debug (signed=0x00) + PPRPLAIN-NOAUTH! outer PFS */
    DLC_PKG_PS5_DEBUG_AES_XTS,    /* PS5 \x7fFIH debug (signed=0x00) + encrypted outer PFS (00..00) */
    DLC_PKG_PS5_RETAIL_ENCRYPTED, /* PS5 \x7fFIH retail (signed!=0x00, e.g. 0x80) encrypted outer PFS */
} dlc_pkg_kind_t;

typedef struct {
    dlc_pkg_kind_t kind;
    uint8_t fih_signed_byte;
    uint16_t superblock_mode;
    uint64_t cnt_offset;
    uint64_t superblock_offset;
    bool has_superblock;
    bool outer_pfs_encrypted;
    char content_id[DLC_CONTENT_ID_LEN + 1];
    char entitlement_id[DLC_ENTITLEMENT_LEN + 1];
} dlc_pkg_info_t;

typedef struct {
    char content_id[DLC_CONTENT_ID_LEN + 1];       /* e.g. UP0001-PPSA01234_00-DLC0000000000001 */
    char entitlement_id[DLC_ENTITLEMENT_LEN + 1];  /* 16-char entitlement label */
    char mount_dir[DLC_PATH_MAX];                  /* Optional addcont* directory path */
    dlc_format_t format;
    bool is_consumable;                            /* PSCONS vs PSAL */
} dlc_entry_t;

typedef struct {
    char title_id[DLC_TITLE_ID_LEN + 1];           /* e.g. PPSA01234 or CUSA01234 */
    char sandbox_app0[DLC_PATH_MAX];               /* Live /mnt/sandbox/<tid>_000/app0 (or empty -> /app0) */
    char game_root[DLC_PATH_MAX];                  /* Game base path or /app0 fallback */
    char fakelib_dir[DLC_PATH_MAX];                /* Existing backport fakelib dir if present */
    char dlc_emu_sprx_dir[DLC_PATH_MAX];           /* Dir holding the 3 dlc_emu .sprx */
    dlc_entry_t entries[DLC_MAX_ENTRIES];
    size_t count;
} dlc_manifest_t;
