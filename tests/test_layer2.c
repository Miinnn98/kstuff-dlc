// tests/test_layer2.c — Real C unit tests for Layer 2 modules + debug logger

#include "dlc_log.h"
#include "dlc_scanner.h"
#include "dlc_types.h"
#include "entitlement_scan.h"
#include "ini_gen.h"
#include "overlay_plan.h"
#include "param_json.h"
#include "shellcore_hook.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    int mount_calls;
    int fail_on_mount;
    int fail_on_write;
    int unmount_calls;
    char unmounted_order[OVERLAY_MAX_MOUNTS][DLC_PATH_MAX];
    char last_src[DLC_PATH_MAX];
    char last_dst[DLC_PATH_MAX];
    char already_mounted_path[DLC_PATH_MAX];
    char ini_path[DLC_PATH_MAX];
    char ini_data[4096];
} mock_ops_ctx_t;

static int mock_mount_nullfs(const char *src, const char *dst, bool ro, void *vctx) {
    (void)ro;
    mock_ops_ctx_t *c = (mock_ops_ctx_t *)vctx;
    c->mount_calls++;
    if (c->fail_on_mount > 0 && c->mount_calls == c->fail_on_mount) {
        return -1;
    }
    snprintf(c->last_src, sizeof(c->last_src), "%s", src);
    snprintf(c->last_dst, sizeof(c->last_dst), "%s", dst);
    return 0;
}

static int mock_unmount_nullfs(const char *dst, void *vctx) {
    mock_ops_ctx_t *c = (mock_ops_ctx_t *)vctx;
    assert(c->unmount_calls < OVERLAY_MAX_MOUNTS);
    snprintf(c->unmounted_order[c->unmount_calls], DLC_PATH_MAX, "%s", dst);
    c->unmount_calls++;
    return 0;
}

static int mock_write_atomic(const char *dst, const void *data, size_t size, void *vctx) {
    mock_ops_ctx_t *c = (mock_ops_ctx_t *)vctx;
    if (c->fail_on_write) {
        return -1;
    }
    snprintf(c->ini_path, sizeof(c->ini_path), "%s", dst);
    assert(size < sizeof(c->ini_data));
    memcpy(c->ini_data, data, size);
    c->ini_data[size] = '\0';
    return 0;
}

static void test_content_id_validation_and_scan(void) {
    assert(dlc_is_valid_content_id("UP0001-PPSA01234_00-DLC0000000000001"));
    assert(!dlc_is_valid_content_id("UP0001-PPSA01234_00-SHORT"));
    assert(!dlc_is_valid_content_id("123456-PPSA01234_00-DLC0000000000001"));

    const char *exact = "UP0001-PPSA01234_00-EXACT00000000001";
    dlc_manifest_t exact_m;
    memset(&exact_m, 0, sizeof(exact_m));
    assert(dlc_scan_buffer_for_ids((const uint8_t *)exact, strlen(exact), "PPSA01234", &exact_m) == 1);
    assert(exact_m.count == 1);

    const char blob[] =
        "xxUP0001-PPSA01234_00-DLC0000000000001\0"
        "UP0001-PPSA01234_00-DLC0000000000001\0"
        "EP0002-PPSA99999_00-OTHER00000000001:"
        "UP0001-PPSA01234_00-DLC0000000000002\0";
    dlc_manifest_t m;
    memset(&m, 0, sizeof(m));
    snprintf(m.title_id, sizeof(m.title_id), "PPSA01234");
    int added = dlc_scan_buffer_for_ids((const uint8_t *)blob, sizeof(blob) - 1, "PPSA01234", &m);
    assert(added == 2);
    assert(m.count == 2);
    assert(strcmp(m.entries[0].content_id, "UP0001-PPSA01234_00-DLC0000000000001") == 0);
    assert(strcmp(m.entries[1].content_id, "UP0001-PPSA01234_00-DLC0000000000002") == 0);
}

static void test_param_json_parser(void) {
    const char *json = "{\n  \"titleId\": \"PPSA01234\",\n  \"contentId\": \"UP0001-PPSA01234_00-BASEGAME00000001\"\n}\n";
    char tid[16] = {0};
    char cid[48] = {0};
    assert(dlc_parse_param_json(json, strlen(json), tid, sizeof(tid), cid, sizeof(cid)) == 0);
    assert(strcmp(tid, "PPSA01234") == 0);
    assert(strcmp(cid, "UP0001-PPSA01234_00-BASEGAME00000001") == 0);
}

static void test_overlay_routing_sandbox_and_unmount(void) {
    dlc_manifest_t ps4;
    memset(&ps4, 0, sizeof(ps4));
    snprintf(ps4.title_id, sizeof(ps4.title_id), "CUSA01234");
    dlc_entry_t e_ps4 = {
        .content_id = "UP0001-CUSA01234_00-DLC0000000000001",
        .format = DLC_FMT_FOLDER_OVERLAY,
    };
    assert(dlc_manifest_add_entry(&ps4, &e_ps4) == 0);
    overlay_plan_t ps4_plan;
    assert(dlc_build_overlay_plan(&ps4, &ps4_plan) == 0);
    assert(ps4_plan.route == DLC_ROUTE_NATIVE_KSTUFF);
    assert(ps4_plan.mount_count == 0);

    dlc_manifest_t ps5;
    memset(&ps5, 0, sizeof(ps5));
    snprintf(ps5.title_id, sizeof(ps5.title_id), "PPSA01234");
    snprintf(ps5.sandbox_app0, sizeof(ps5.sandbox_app0), "/mnt/sandbox/PPSA01234_000/app0");
    snprintf(ps5.fakelib_dir, sizeof(ps5.fakelib_dir), "/user/app/PPSA01234/fakelib");
    snprintf(ps5.dlc_emu_sprx_dir, sizeof(ps5.dlc_emu_sprx_dir), "/data/kstuff-dlc/sprx");

    dlc_entry_t e_native = {
        .content_id = "UP0001-PPSA01234_00-FPKG000000000001",
        .format = DLC_FMT_PS5_FPKG_AES_XTS,
    };
    dlc_entry_t e_folder = {
        .content_id = "UP0001-PPSA01234_00-DLC0000000000001",
        .mount_dir = "/data/dlc/PPSA01234/addcont0",
        .format = DLC_FMT_FOLDER_OVERLAY,
        .is_consumable = false,
    };
    assert(dlc_manifest_add_entry(&ps5, &e_native) == 0);
    assert(dlc_manifest_add_entry(&ps5, &e_folder) == 0);
    assert(dlc_manifest_add_entry(&ps5, &e_folder) == 1); /* duplicate ignored */

    overlay_plan_t ps5_plan;
    assert(dlc_build_overlay_plan(&ps5, &ps5_plan) == 0);
    assert(ps5_plan.route == DLC_ROUTE_USERLAND_OVERLAY);
    assert(ps5_plan.mount_count == 3);
    assert(strcmp(ps5_plan.mounts[0].src_path, "/user/app/PPSA01234/fakelib") == 0);
    assert(strcmp(ps5_plan.mounts[0].dst_path, "/mnt/sandbox/PPSA01234_000/app0/fakelib") == 0);
    assert(strcmp(ps5_plan.mounts[1].dst_path, "/mnt/sandbox/PPSA01234_000/app0/sce_module") == 0);
    assert(strcmp(ps5_plan.mounts[2].dst_path, "/mnt/sandbox/PPSA01234_000/app0/addcont0") == 0);

    /* Redundant self-mount (src == dst) for fakelib inside app0 must be skipped. */
    dlc_manifest_t self_fakelib = ps5;
    snprintf(self_fakelib.fakelib_dir, sizeof(self_fakelib.fakelib_dir),
             "/mnt/sandbox/PPSA01234_000/app0/fakelib");
    overlay_plan_t self_plan;
    assert(dlc_build_overlay_plan(&self_fakelib, &self_plan) == 0);
    assert(self_plan.mount_count == 2);
    assert(strcmp(self_plan.mounts[0].dst_path, "/mnt/sandbox/PPSA01234_000/app0/sce_module") == 0);
    assert(strcmp(self_plan.mounts[1].dst_path, "/mnt/sandbox/PPSA01234_000/app0/addcont0") == 0);

    nullfs_mount_spec_t spec;
    assert(dlc_build_nullfs_spec(&ps5_plan.mounts[0], &spec) == 0);
    assert(spec.pair_count == 4);
    assert(strcmp(spec.vals[0], "nullfs") == 0);

    mock_ops_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    dlc_apply_ops_t ops = {
        .mount_nullfs = mock_mount_nullfs,
        .unmount_nullfs = mock_unmount_nullfs,
        .write_file_atomic = mock_write_atomic,
        .ctx = &ctx,
    };
    assert(dlc_apply_overlay_plan_with_ops(&ps5, &ps5_plan, &ops) == 0);
    assert(ctx.mount_calls == 3);
    assert(strcmp(ctx.ini_path, "/mnt/sandbox/PPSA01234_000/app0/dlc_emu.ini") == 0);
    assert(strstr(ctx.ini_data, "[UP0001-PPSA01234_00-DLC0000000000001]") != NULL);
    assert(strstr(ctx.ini_data, "FPKG000000000001") == NULL);

    /* Verify reverse-order unmount on sandbox close */
    char mounted[OVERLAY_MAX_MOUNTS][DLC_PATH_MAX];
    for (size_t i = 0; i < ps5_plan.mount_count; i++) {
        snprintf(mounted[i], DLC_PATH_MAX, "%s", ps5_plan.mounts[i].dst_path);
    }
    assert(dlc_unmount_overlay_paths_with_ops(mounted, ps5_plan.mount_count, &ops) == 0);
    assert(ctx.unmount_calls == 3);
    assert(strcmp(ctx.unmounted_order[0], "/mnt/sandbox/PPSA01234_000/app0/addcont0") == 0);
    assert(strcmp(ctx.unmounted_order[1], "/mnt/sandbox/PPSA01234_000/app0/sce_module") == 0);
    assert(strcmp(ctx.unmounted_order[2], "/mnt/sandbox/PPSA01234_000/app0/fakelib") == 0);

    /* Verify partial failure rolls back prior mounts in reverse order. */
    memset(&ctx, 0, sizeof(ctx));
    ctx.fail_on_mount = 2;
    assert(dlc_apply_overlay_plan_with_ops(&ps5, &ps5_plan, &ops) == -1);
    assert(ctx.unmount_calls == 1);
    assert(strcmp(ctx.unmounted_order[0], "/mnt/sandbox/PPSA01234_000/app0/fakelib") == 0);

    memset(&ctx, 0, sizeof(ctx));
    ctx.fail_on_write = 1;
    assert(dlc_apply_overlay_plan_with_ops(&ps5, &ps5_plan, &ops) == -1);
    assert(ctx.unmount_calls == 3);
    assert(strcmp(ctx.unmounted_order[0], "/mnt/sandbox/PPSA01234_000/app0/addcont0") == 0);
    assert(strcmp(ctx.unmounted_order[1], "/mnt/sandbox/PPSA01234_000/app0/sce_module") == 0);
    assert(strcmp(ctx.unmounted_order[2], "/mnt/sandbox/PPSA01234_000/app0/fakelib") == 0);
}

static void write_test_file(const char *path, const char *content) {
    FILE *fp = fopen(path, "wb");
    assert(fp != NULL);
    assert(fwrite(content, 1, strlen(content), fp) == strlen(content));
    assert(fclose(fp) == 0);
}

static void read_test_file(const char *path, char *out, size_t cap) {
    FILE *fp = fopen(path, "rb");
    assert(fp != NULL);
    size_t n = fread(out, 1, cap - 1, fp);
    out[n] = '\0';
    fclose(fp);
}

static void test_merged_sce_module_staging_and_cleanup(void) {
    const char *base = "/tmp/kstuff_dlc_test_stage";
    const char *app0 = "/tmp/kstuff_dlc_test_stage/app0";
    const char *app_mod = "/tmp/kstuff_dlc_test_stage/app0/sce_module";
    const char *sprx = "/tmp/kstuff_dlc_test_stage/sprx";
    const char *stage_root = "/tmp/kstuff_dlc_test_stage/stage";

    dlc_cleanup_stage_dir("PPSA01234", stage_root);
    unlink("/tmp/kstuff_dlc_test_stage/app0/sce_module/libc.sprx");
    unlink("/tmp/kstuff_dlc_test_stage/app0/sce_module/libSceAppContent.sprx");
    unlink("/tmp/kstuff_dlc_test_stage/sprx/libSceAppContent.sprx");
    unlink("/tmp/kstuff_dlc_test_stage/sprx/libSceNpEntitlementAccess.sprx");
    rmdir(app_mod);
    rmdir(app0);
    rmdir(sprx);
    rmdir(stage_root);
    rmdir(base);

    assert(mkdir(base, 0755) == 0);
    assert(mkdir(app0, 0755) == 0);
    assert(mkdir(app_mod, 0755) == 0);
    assert(mkdir(sprx, 0755) == 0);

    write_test_file("/tmp/kstuff_dlc_test_stage/app0/sce_module/libc.sprx", "orig_libc");
    write_test_file("/tmp/kstuff_dlc_test_stage/app0/sce_module/libSceAppContent.sprx", "stock_stub");
    write_test_file("/tmp/kstuff_dlc_test_stage/sprx/libSceAppContent.sprx", "emu_appcontent");
    write_test_file("/tmp/kstuff_dlc_test_stage/sprx/libSceNpEntitlementAccess.sprx", "emu_np");

    char out[DLC_PATH_MAX] = {0};
    assert(dlc_prepare_merged_sce_module("PPSA01234", app0, sprx, stage_root, out, sizeof(out)) == 0);
    assert(strcmp(out, "/tmp/kstuff_dlc_test_stage/stage/PPSA01234/sce_module") == 0);

    char buf[64];
    read_test_file("/tmp/kstuff_dlc_test_stage/stage/PPSA01234/sce_module/libc.sprx", buf, sizeof(buf));
    assert(strcmp(buf, "orig_libc") == 0);
    read_test_file("/tmp/kstuff_dlc_test_stage/stage/PPSA01234/sce_module/libSceAppContent.sprx", buf, sizeof(buf));
    assert(strcmp(buf, "emu_appcontent") == 0);
    read_test_file("/tmp/kstuff_dlc_test_stage/stage/PPSA01234/sce_module/libSceNpEntitlementAccess.sprx", buf, sizeof(buf));
    assert(strcmp(buf, "emu_np") == 0);

    dlc_cleanup_stage_dir("PPSA01234", stage_root);
    struct stat st;
    assert(stat("/tmp/kstuff_dlc_test_stage/stage/PPSA01234", &st) != 0);

    unlink("/tmp/kstuff_dlc_test_stage/app0/sce_module/libc.sprx");
    unlink("/tmp/kstuff_dlc_test_stage/app0/sce_module/libSceAppContent.sprx");
    unlink("/tmp/kstuff_dlc_test_stage/sprx/libSceAppContent.sprx");
    unlink("/tmp/kstuff_dlc_test_stage/sprx/libSceNpEntitlementAccess.sprx");
    rmdir(app_mod);
    rmdir(app0);
    rmdir(sprx);
    rmdir(stage_root);
    rmdir(base);
}

static void test_ini_preset_loader_and_preservation(void) {
    const char *preset_path = "/tmp/test_preset_dlc_emu.ini";
    unlink(preset_path);
    FILE *fp = fopen(preset_path, "wb");
    assert(fp != NULL);
    const char *ini_src =
        "; User preset\n"
        "[UP0001-PPSA01234_00-CONSUMABLE000001]\n"
        "entitlement = CUSTOMCONS000001\n"
        "type = PSCONS\n\n"
        "[UP0001-PPSA01234_00-UNLOCKER00000002]\n"
        "type=PSAL\n";
    fwrite(ini_src, 1, strlen(ini_src), fp);
    fclose(fp);

    dlc_manifest_t m;
    memset(&m, 0, sizeof(m));
    snprintf(m.title_id, sizeof(m.title_id), "PPSA01234");
    int loaded = dlc_load_ini_presets(preset_path, &m);
    assert(loaded == 2);
    assert(m.entries[0].is_consumable == true);
    assert(strcmp(m.entries[0].entitlement_id, "CUSTOMCONS000001") == 0);
    assert(m.entries[1].is_consumable == false);

    /* Scanning an eboot buffer containing the same ID must NOT overwrite PSCONS/custom label */
    const char *eboot_blob = "UP0001-PPSA01234_00-CONSUMABLE000001";
    int scan_added = dlc_scan_buffer_for_ids((const uint8_t *)eboot_blob, strlen(eboot_blob), "PPSA01234", &m);
    assert(scan_added == 0);
    assert(m.entries[0].is_consumable == true);
    assert(strcmp(m.entries[0].entitlement_id, "CUSTOMCONS000001") == 0);
    unlink(preset_path);
}

static void test_debug_logger_file_and_rotation(void) {
    const char *marker = "/tmp/test_kstuff_dlc.debug";
    const char *log_path = "/tmp/test_kstuff_dlc.log";
    const char *rot_path = "/tmp/test_kstuff_dlc.log.1";
    unlink(marker);
    unlink(log_path);
    unlink(rot_path);

    FILE *mfp = fopen(marker, "wb");
    assert(mfp != NULL);
    fclose(mfp);

    dlc_log_init("test_tag", log_path, marker);
    assert(dlc_log_is_debug());
    dlc_log_set_max_bytes(256);

    for (int i = 0; i < 10; i++) {
        dlc_logf(DLC_LOG_DEBUG, "debug rotation line %d padding padding padding padding", i);
    }

    FILE *lfp = fopen(log_path, "rb");
    assert(lfp != NULL);
    char buf[512] = {0};
    size_t n = fread(buf, 1, sizeof(buf) - 1, lfp);
    fclose(lfp);
    assert(n > 0);
    assert(strstr(buf, "[test_tag][DEBUG]") != NULL);

    FILE *rfp = fopen(rot_path, "rb");
    assert(rfp != NULL);
    fclose(rfp);

    dlc_log_shutdown();
    unlink(marker);
    unlink(log_path);
    unlink(rot_path);
}

static int mock_is_mounted(const char *dst_path, void *ctx) {
    mock_ops_ctx_t *m = (mock_ops_ctx_t *)ctx;
    if (!m || !dst_path || m->already_mounted_path[0] == '\0') {
        return 0;
    }
    return strcmp(dst_path, m->already_mounted_path) == 0 ? 1 : 0;
}

static void test_nullfs_mount_guard_and_selective_rollback(void) {
    assert(dlc_is_exact_nullfs_mount("nullfs",
                                     "/mnt/sandbox/PPSA01234_000/app0/sce_module",
                                     "/mnt/sandbox/PPSA01234_000/app0/sce_module") == 1);
    assert(dlc_is_exact_nullfs_mount("nullfs",
                                     "/mnt/sandbox/PPSA01234_000/app0/sce_module/",
                                     "/mnt/sandbox/PPSA01234_000/app0/sce_module") == 1);
    assert(dlc_is_exact_nullfs_mount("nullfs",
                                     "/mnt/sandbox/PPSA01234_000/app0",
                                     "/mnt/sandbox/PPSA01234_000/app0/sce_module") == 0);
    assert(dlc_is_exact_nullfs_mount("pfs",
                                     "/mnt/sandbox/PPSA01234_000/app0/sce_module",
                                     "/mnt/sandbox/PPSA01234_000/app0/sce_module") == 0);

    dlc_manifest_t manifest;
    memset(&manifest, 0, sizeof(manifest));
    snprintf(manifest.title_id, sizeof(manifest.title_id), "PPSA01234");
    snprintf(manifest.sandbox_app0, sizeof(manifest.sandbox_app0), "/mnt/sandbox/PPSA01234_000/app0");
    snprintf(manifest.dlc_emu_sprx_dir, sizeof(manifest.dlc_emu_sprx_dir), "/data/kstuff-dlc/sprx");

    dlc_entry_t e;
    memset(&e, 0, sizeof(e));
    snprintf(e.content_id, sizeof(e.content_id), "UP0001-PPSA01234_00-ADDCONT000000001");
    snprintf(e.entitlement_id, sizeof(e.entitlement_id), "ADDCONT000000001");
    snprintf(e.mount_dir, sizeof(e.mount_dir), "/data/dlc/PPSA01234/addcont0");
    e.format = DLC_FMT_FOLDER_OVERLAY;
    assert(dlc_manifest_add_entry(&manifest, &e) == 0);

    overlay_plan_t plan;
    assert(dlc_build_overlay_plan(&manifest, &plan) == 0);
    assert(plan.mount_count == 2);

    mock_ops_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    snprintf(ctx.already_mounted_path, sizeof(ctx.already_mounted_path),
             "%s", plan.mounts[0].dst_path);
    ctx.fail_on_write = 1;

    dlc_apply_ops_t ops = {
        .mount_nullfs = mock_mount_nullfs,
        .unmount_nullfs = mock_unmount_nullfs,
        .write_file_atomic = mock_write_atomic,
        .is_mounted = mock_is_mounted,
        .ctx = &ctx,
    };
    assert(dlc_apply_overlay_plan_with_ops(&manifest, &plan, &ops) == -1);
    assert(ctx.mount_calls == 1);
    assert(strcmp(ctx.last_dst, plan.mounts[1].dst_path) == 0);
    assert(ctx.unmount_calls == 1);
    assert(strcmp(ctx.unmounted_order[0], plan.mounts[1].dst_path) == 0);

    ctx.fail_on_write = 0;
    ctx.mount_calls = 0;
    ctx.unmount_calls = 0;
    assert(dlc_apply_overlay_plan_with_ops(&manifest, &plan, &ops) == 0);
    assert(ctx.mount_calls == 1);
    assert(ctx.unmount_calls == 0);
    assert(strstr(ctx.ini_data, "UP0001-PPSA01234_00-ADDCONT000000001") != NULL);
}

static void store_le16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
}

static void store_le64(uint8_t *p, uint64_t v) {
    for (int i = 0; i < 8; i++) {
        p[i] = (uint8_t)((v >> (8 * i)) & 0xffu);
    }
}

static void write_synth_ps5_pkg(const char *path,
                                uint8_t signed_byte,
                                const char *content_id,
                                bool plaintext_seed) {
    enum { SB_OFF = 0x1000, CNT_OFF = 0x2000, TOTAL_SZ = 0x2100 };
    uint8_t *buf = calloc(1, TOTAL_SZ);
    assert(buf != NULL);

    memcpy(buf, "\x7f" "FIH", 4);
    buf[5] = signed_byte;
    store_le64(buf + 0x10, 0x10000ULL);
    store_le64(buf + 0x20, SB_OFF);
    store_le64(buf + 0x28, 0x10000ULL);
    store_le64(buf + 0x58, CNT_OFF);
    store_le64(buf + 0x60, 0x10000ULL);

    store_le64(buf + SB_OFF + 0x00, 2ULL);
    store_le64(buf + SB_OFF + 0x08, 0x20130315ULL);
    store_le16(buf + SB_OFF + 0x1c, 0x000du);
    store_le64(buf + SB_OFF + 0x20, 0x10000ULL);
    if (plaintext_seed) {
        memcpy(buf + SB_OFF + 0x370, "PPRPLAIN-NOAUTH!", 16);
    } else {
        for (size_t i = 0; i < 16; i++) {
            buf[SB_OFF + 0x370 + i] = (uint8_t)(0xa0u + i);
        }
    }

    memcpy(buf + CNT_OFF, "\x7f" "CNT", 4);
    memcpy(buf + CNT_OFF + 0x40, content_id, DLC_CONTENT_ID_LEN);

    FILE *fp = fopen(path, "wb");
    assert(fp != NULL);
    assert(fwrite(buf, 1, TOTAL_SZ, fp) == TOTAL_SZ);
    assert(fclose(fp) == 0);
    free(buf);
}

static void write_synth_ps4_pkg(const char *path, const char *content_id) {
    uint8_t buf[0x100];
    memset(buf, 0, sizeof(buf));
    memcpy(buf, "\x7f" "CNT", 4);
    memcpy(buf + 0x40, content_id, DLC_CONTENT_ID_LEN);
    FILE *fp = fopen(path, "wb");
    assert(fp != NULL);
    assert(fwrite(buf, 1, sizeof(buf), fp) == sizeof(buf));
    assert(fclose(fp) == 0);
}

static void test_addcont_pkg_header_inspection_and_scan(void) {
    const char *root = "/tmp/kstuff_dlc_test_addcont";
    const char *d_retail = "/tmp/kstuff_dlc_test_addcont/00000000PREORDER";
    const char *d_aes = "/tmp/kstuff_dlc_test_addcont/DEBUGAES00000001";
    const char *d_plain = "/tmp/kstuff_dlc_test_addcont/DEBUGPLN00000002";
    const char *d_json = "/tmp/kstuff_dlc_test_addcont/JSONONLY00000003";
    const char *p_retail = "/tmp/kstuff_dlc_test_addcont/00000000PREORDER/ac.pkg";
    const char *p_aes = "/tmp/kstuff_dlc_test_addcont/DEBUGAES00000001/ac.pkg";
    const char *p_plain = "/tmp/kstuff_dlc_test_addcont/DEBUGPLN00000002/ac.pkg";
    const char *p_json = "/tmp/kstuff_dlc_test_addcont/JSONONLY00000003/ac.json";
    const char *p_ps4 = "/tmp/kstuff_dlc_test_addcont/ps4_ac.pkg";

    unlink(p_retail);
    unlink(p_aes);
    unlink(p_plain);
    unlink(p_json);
    unlink(p_ps4);
    rmdir(d_retail);
    rmdir(d_aes);
    rmdir(d_plain);
    rmdir(d_json);
    rmdir(root);

    assert(mkdir(root, 0755) == 0);
    assert(mkdir(d_retail, 0755) == 0);
    assert(mkdir(d_aes, 0755) == 0);
    assert(mkdir(d_plain, 0755) == 0);
    assert(mkdir(d_json, 0755) == 0);

    write_synth_ps5_pkg(p_retail, 0x80, "EP1004-PPSA38500_00-00000000PREORDER", false);
    write_synth_ps5_pkg(p_aes, 0x00, "EP1004-PPSA38500_00-DEBUGAES00000001", false);
    write_synth_ps5_pkg(p_plain, 0x00, "EP1004-PPSA38500_00-DEBUGPLN00000002", true);
    write_test_file(p_json, "{\"url\":\"https://example.invalid/EP1004-PPSA38500_00-JSONONLY00000003.pkg\"}");
    write_synth_ps4_pkg(p_ps4, "UP0001-CUSA01234_00-PS4DLC0000000001");

    dlc_pkg_info_t info;
    assert(dlc_inspect_pkg_header(p_retail, &info) == 0);
    assert(info.kind == DLC_PKG_PS5_RETAIL_ENCRYPTED);
    assert(info.fih_signed_byte == 0x80);
    assert(info.outer_pfs_encrypted == true);
    assert(info.has_superblock == true);
    assert(info.superblock_mode == 0x000d);
    assert(strcmp(info.content_id, "EP1004-PPSA38500_00-00000000PREORDER") == 0);
    assert(strcmp(info.entitlement_id, "00000000PREORDER") == 0);

    assert(dlc_inspect_pkg_header(p_aes, &info) == 0);
    assert(info.kind == DLC_PKG_PS5_DEBUG_AES_XTS);
    assert(info.fih_signed_byte == 0x00);
    assert(info.outer_pfs_encrypted == true);
    assert(strcmp(info.content_id, "EP1004-PPSA38500_00-DEBUGAES00000001") == 0);

    assert(dlc_inspect_pkg_header(p_plain, &info) == 0);
    assert(info.kind == DLC_PKG_PS5_DEBUG_PLAIN);
    assert(info.fih_signed_byte == 0x00);
    assert(info.outer_pfs_encrypted == false);

    assert(dlc_inspect_pkg_header(p_ps4, &info) == 0);
    assert(info.kind == DLC_PKG_PS4_CNT);
    assert(strcmp(info.content_id, "UP0001-CUSA01234_00-PS4DLC0000000001") == 0);

    dlc_manifest_t m;
    memset(&m, 0, sizeof(m));
    snprintf(m.title_id, sizeof(m.title_id), "PPSA38500");
    int added = dlc_scan_user_addcont_dir(root, &m);
    assert(added == 4);
    assert(m.count == 4);

    char ini[4096];
    int ini_len = dlc_ini_generate(&m, ini, sizeof(ini));
    assert(ini_len > 0);
    /* Retail encrypted + ac.json fallback emit PSAL entitlements with zero extraction. */
    assert(strstr(ini, "[EP1004-PPSA38500_00-00000000PREORDER]") != NULL);
    assert(strstr(ini, "[EP1004-PPSA38500_00-JSONONLY00000003]") != NULL);
    /* Debug FPKGs stay on Layer 1 native kstuff (not emitted into dlc_emu.ini). */
    assert(strstr(ini, "DEBUGAES00000001") == NULL);
    assert(strstr(ini, "DEBUGPLN00000002") == NULL);

    unlink(p_retail);
    unlink(p_aes);
    unlink(p_plain);
    unlink(p_json);
    unlink(p_ps4);
    rmdir(d_retail);
    rmdir(d_aes);
    rmdir(d_plain);
    rmdir(d_json);
    rmdir(root);
}

int main(void) {
    test_content_id_validation_and_scan();
    test_param_json_parser();
    test_overlay_routing_sandbox_and_unmount();
    test_merged_sce_module_staging_and_cleanup();
    test_ini_preset_loader_and_preservation();
    test_debug_logger_file_and_rotation();
    test_nullfs_mount_guard_and_selective_rollback();
    test_addcont_pkg_header_inspection_and_scan();
    printf("test_layer2: all C unit tests passed\n");
    return 0;
}
