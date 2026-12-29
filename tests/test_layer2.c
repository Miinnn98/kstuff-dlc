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
#include <unistd.h>

typedef struct {
    int mount_calls;
    int unmount_calls;
    char unmounted_order[OVERLAY_MAX_MOUNTS][DLC_PATH_MAX];
    char last_src[DLC_PATH_MAX];
    char last_dst[DLC_PATH_MAX];
    char ini_path[DLC_PATH_MAX];
    char ini_data[4096];
} mock_ops_ctx_t;

static int mock_mount_nullfs(const char *src, const char *dst, bool ro, void *vctx) {
    (void)ro;
    mock_ops_ctx_t *c = (mock_ops_ctx_t *)vctx;
    c->mount_calls++;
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

    const char *blob =
        "xxUP0001-PPSA01234_00-DLC0000000000001\0"
        "UP0001-PPSA01234_00-DLC0000000000001\0"
        "EP0002-PPSA99999_00-OTHER00000000001\0"
        "UP0001-PPSA01234_00-DLC0000000000002\0";
    dlc_manifest_t m;
    memset(&m, 0, sizeof(m));
    snprintf(m.title_id, sizeof(m.title_id), "PPSA01234");
    int added = dlc_scan_buffer_for_ids((const uint8_t *)blob, 158, "PPSA01234", &m);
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
    snprintf(ps5.fakelib_dir, sizeof(ps5.fakelib_dir), "/mnt/sandbox/PPSA01234_000/app0/fakelib");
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
    assert(strcmp(ps5_plan.mounts[0].dst_path, "/mnt/sandbox/PPSA01234_000/app0/fakelib") == 0);
    assert(strcmp(ps5_plan.mounts[1].dst_path, "/mnt/sandbox/PPSA01234_000/app0/sce_module") == 0);
    assert(strcmp(ps5_plan.mounts[2].dst_path, "/mnt/sandbox/PPSA01234_000/app0/addcont0") == 0);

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

int main(void) {
    test_content_id_validation_and_scan();
    test_param_json_parser();
    test_overlay_routing_sandbox_and_unmount();
    test_ini_preset_loader_and_preservation();
    test_debug_logger_file_and_rotation();
    printf("test_layer2: all C unit tests passed\n");
    return 0;
}
