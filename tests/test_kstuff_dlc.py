"""Host unit & structural tests for kstuff-dlc (Layer 1 + Layer 2 + Firmware 14.00-14.42)."""

import hashlib
import os
import re
import struct
import sys
import tempfile
import unittest

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO_ROOT, "scripts"))
import analyze_logs  # noqa: E402
import inspect_ac_pkg  # noqa: E402

CONTENT_ID_RE = re.compile(r"^[A-Z]{2}[0-9]{4}-[A-Z]{4}[0-9]{5}_[0-9]{2}-[A-Z0-9_-]{16}$")
SUPPORTED_14XX = ["1400", "1410", "1420", "1422", "1423", "1440", "1442"]


def route_for_format(fmt: str) -> str:
    native = {"PS4_FPKG", "PS5_FPKG_PLAIN", "PS5_FPKG_AES_XTS"}
    if fmt in native:
        return "NATIVE_KSTUFF"
    return "USERLAND_OVERLAY"


class TestKstuffDlc(unittest.TestCase):
    def test_repo_layout_exists(self):
        required = [
            "Makefile",
            "README.md",
            "GUIDE.md",
            "LICENSE",
            ".gitmodules",
            ".github/ISSUE_TEMPLATE/bug_report.yml",
            "scripts/analyze_logs.py",
            "scripts/inspect_ac_pkg.py",
            "launcher/Makefile",
            "launcher/main.c",
            "launcher/payloads.S",
            "layer1_kstuff/Makefile",
            "layer1_kstuff/src/main.c",
            "layer1_kstuff/src/fpkg/fpkg_key_hook.S",
            "layer1_kstuff/src/fpkg/fpkg_license.c",
            "layer1_kstuff/src/fpkg/fpkg_patch.c",
            "layer1_kstuff/src/uelf/fpkg_keyed.c",
            "layer2_dlc_daemon/Makefile",
            "layer2_dlc_daemon/include/dlc_log.h",
            "layer2_dlc_daemon/include/dlc_types.h",
            "layer2_dlc_daemon/include/ini_gen.h",
            "layer2_dlc_daemon/include/entitlement_scan.h",
            "layer2_dlc_daemon/include/overlay_plan.h",
            "layer2_dlc_daemon/include/param_json.h",
            "layer2_dlc_daemon/include/dlc_scanner.h",
            "layer2_dlc_daemon/include/shellcore_hook.h",
            "layer2_dlc_daemon/src/main.c",
            "layer2_dlc_daemon/src/dlc_log.c",
            "layer2_dlc_daemon/src/ini_gen.c",
            "layer2_dlc_daemon/src/entitlement_scan.c",
            "layer2_dlc_daemon/src/overlay_plan.c",
            "layer2_dlc_daemon/src/param_json.c",
            "layer2_dlc_daemon/src/dlc_scanner.c",
            "layer2_dlc_daemon/src/shellcore_hook.c",
            "tests/test_layer2.c",
        ]
        for rel in required:
            full = os.path.join(REPO_ROOT, rel)
            self.assertTrue(os.path.isfile(full), f"Missing {rel}")

    def test_14xx_firmware_coverage_complete(self):
        with open(os.path.join(REPO_ROOT, "layer1_kstuff/src/core/offsets.c"), encoding="utf-8") as fp:
            offsets_c = fp.read()
        with open(os.path.join(REPO_ROOT, "layer1_kstuff/src/core/core_main.c"), encoding="utf-8") as fp:
            core_main = fp.read()
        with open(os.path.join(REPO_ROOT, "layer1_kstuff/include/fpkg-keytab.h"), encoding="utf-8") as fp:
            keytab_h = fp.read()
        with open(os.path.join(REPO_ROOT, "layer1_kstuff/include/fpkg-firmware-profile.h"), encoding="utf-8") as fp:
            fw_profile_h = fp.read()
        with open(os.path.join(REPO_ROOT, "layer1_kstuff/src/fpkg/fpkg_profiles.inc"), encoding="utf-8") as fp:
            fpkg_profiles = fp.read()
        with open(os.path.join(REPO_ROOT, "layer1_kstuff/src/fpkg/fpkg_msgbuf_profiles.inc"), encoding="utf-8") as fp:
            msgbuf_profiles = fp.read()

        for fw in SUPPORTED_14XX:
            fw_under = f"{fw[:2]}_{fw[2:]}"
            self.assertTrue(os.path.isfile(os.path.join(REPO_ROOT, f"layer1_kstuff/src/core/offsets/{fw_under}.h")))
            self.assertTrue(os.path.isfile(os.path.join(REPO_ROOT, f"layer1_kstuff/src/core/shellcore_patches/{fw_under}.h")))
            self.assertIn(f"case 0x{fw}:", offsets_c)
            self.assertIn(f"FW({fw});", core_main)
            self.assertIn(f"0x{fw}", keytab_h)
            self.assertIn(f"0x{fw}U", fw_profile_h)
            self.assertIn(f"0x{fw}0000U", fpkg_profiles)
            self.assertIn(f"0x{fw}0000U", msgbuf_profiles)

    def test_layer1_clean_degradation_and_p2_invariants(self):
        fpkg_patch = os.path.join(REPO_ROOT, "layer1_kstuff/src/fpkg/fpkg_patch.c")
        with open(fpkg_patch, "r", encoding="utf-8") as fp:
            src = fp.read()
        self.assertIn("result == FPKG_PATCH_FAILURE || result == FPKG_PATCH_NO_REPLY", src)

        shared_area = os.path.join(REPO_ROOT, "layer1_kstuff/src/uelf/shared_area.h")
        with open(shared_area, "r", encoding="utf-8") as fp:
            sa = fp.read()
        self.assertIn("SHARED_FPKG_CLEANUP_SLOTS", sa)
        self.assertIn("0xdeabc0ffee000000ull", sa)

    def test_layer2_sandbox_and_sigpipe_invariants(self):
        with open(os.path.join(REPO_ROOT, "layer2_dlc_daemon/src/main.c"), encoding="utf-8") as fp:
            main_c = fp.read()
        with open(os.path.join(REPO_ROOT, "launcher/main.c"), encoding="utf-8") as fp:
            launcher_c = fp.read()
        self.assertIn("/mnt/sandbox", main_c)
        self.assertIn("prune_closed_sandboxes", main_c)
        self.assertIn("dlc_unmount_overlay_paths", main_c)
        self.assertIn("app0_is_ready", main_c)
        self.assertIn("dlc_path_is_nullfs_mounted", main_c)
        self.assertIn("POLL_FAST_US", main_c)
        self.assertIn("signal(SIGPIPE, SIG_IGN)", main_c)
        self.assertIn("signal(SIGPIPE, SIG_IGN)", launcher_c)

        with open(os.path.join(REPO_ROOT, "layer1_kstuff/src/uelf/shared_area.h"), encoding="utf-8") as fp:
            sa_h = fp.read()
        self.assertIn("SHARED_FSELF_P3_TRACE_SLOTS = 512", sa_h)

        with open(os.path.join(REPO_ROOT, "layer1_kstuff/src/fpkg/fpkg_bootstrap_layout.h"), encoding="utf-8") as fp:
            layout_h = fp.read()
        with open(os.path.join(REPO_ROOT, "layer1_kstuff/src/fpkg/fpkg_msgbuf_backend.c"), encoding="utf-8") as fp:
            backend_c = fp.read()
        with open(os.path.join(REPO_ROOT, "layer1_kstuff/src/fpkg/fpkg_alias_worker.S"), encoding="utf-8") as fp:
            worker_s = fp.read()
        with open(os.path.join(REPO_ROOT, "layer2_dlc_daemon/src/dlc_scanner.c"), encoding="utf-8") as fp:
            scanner_c = fp.read()
        self.assertIn("FPKG_BOOTSTRAP_DECI_MAGIC_KEEP_GATE", layout_h)
        self.assertIn("FPKG_BOOTSTRAP_RESULT_LIVE", layout_h)
        self.assertIn("set_keep_gate", backend_c)
        self.assertIn("cbnz w15, .Ldo_restore", worker_s)
        self.assertIn("skipped eboot.bin scan", scanner_c)

        with open(os.path.join(REPO_ROOT, "layer1_kstuff/src/fpkg/a53_transport.c"), encoding="utf-8") as fp:
            transport_c = fp.read()
        with open(os.path.join(REPO_ROOT, "layer1_kstuff/src/fpkg/fpkg_manager.c"), encoding="utf-8") as fp:
            manager_c = fp.read()
        self.assertNotIn("cached_mailbox_valid", transport_c)
        self.assertIn("return initialize_mailbox();", transport_c)
        self.assertIn("active_polls=%u", manager_c)

    def test_content_id_pattern(self):
        self.assertRegex("UP0001-PPSA01234_00-DLC0000000000001", CONTENT_ID_RE)
        self.assertNotRegex("UP0001-PPSA01234_00-SHORT", CONTENT_ID_RE)

    def test_routing_rules(self):
        self.assertEqual(route_for_format("PS4_FPKG"), "NATIVE_KSTUFF")
        self.assertEqual(route_for_format("PS5_FPKG_PLAIN"), "NATIVE_KSTUFF")
        self.assertEqual(route_for_format("PS5_FPKG_AES_XTS"), "NATIVE_KSTUFF")
        self.assertEqual(route_for_format("FOLDER_OVERLAY"), "USERLAND_OVERLAY")
        self.assertEqual(route_for_format("ENTITLEMENT_ONLY"), "USERLAND_OVERLAY")

    def test_log_analyzer_extracts_firmware_p2_and_errors(self):
        sample = [
            "[+0000100ms][dlc_daemon][INFO] Layer 2 active fw=0x14400000 (debug=1, file_log=1)",
            "[+0000110ms][dlc_daemon][INFO] sprx staging dir /data/kstuff-dlc/sprx: 3/3 dlc_emu modules found",
            "kstuff-ng: fpkg: A53 key hook for encrypted FPKGs verified",
            "kstuff-ng: license: UP0001-PPSA01234_00-DLC0000000000001 skipped (/user/addcont/PPSA01234/ac.pkg): non-default passcode or unreadable RIF",
            "P2 keyed reserve slot=0 td=fffff80012345678",
            "P2 keyed release slots=0x1",
            "[+0000240ms][dlc_daemon][DEBUG] PPSA01234: scanned /mnt/sandbox/PPSA01234_000/app0/eboot.bin (encrypted_self=1) -> 0 Content ID(s)",
            "[+0000250ms][dlc_daemon][DEBUG] nmount(/data/dlc/PPSA01234/addcont0 -> /mnt/sandbox/PPSA01234_000/app0/addcont0, ro=1) ok",
            "[+0000260ms][dlc_daemon][INFO] applied overlay for PPSA01234 in /mnt/sandbox/PPSA01234_000/app0 (2 entries, 3 mounts)",
            "[+0000400ms][dlc_daemon][ERROR] nmount(/bad -> /mnt/sandbox/PPSA01234_000/app0/bad) failed (errno=2: No such file or directory)",
        ]
        s = analyze_logs.summarize_lines(sample)
        self.assertEqual(s["firmware"], ["0x14400000"])
        self.assertEqual(len(s["errors"]), 1)
        self.assertEqual(len(s["layer1_p2"]), 2)
        self.assertEqual(len(s["layer2_mounts"]), 4)
        self.assertEqual(len(s["layer1_licenses"]), 1)
        md = analyze_logs.format_markdown(s, ["kstuff-dlc.log"])
        self.assertIn("0x14400000", md)
        self.assertIn("errno=2", md)
        self.assertIn("P2 keyed reserve", md)

    def test_log_analyzer_ignores_benign_debug_errno_and_tracks_sessions_stalls(self):
        sample = [
            "=== kstuff session start fw=0x14400005 (KSTUFF_P3_FILE_LOG=1) ===",
            "409.485 kstuff-ng: DIAG P3 writer hb stage=p2 for_ms=10107 iter=2 klog_busy_ms=0",
            "798.241 kstuff-ng: DIAG P3 writer hb stage=probe for_ms=8956 iter=4291 klog_busy_ms=0",
            "419.500 kstuff-ng: fpkg: install_patch finished rc=0 key_hook=1 elapsed_ms=10100",
            "432.595 kstuff-ng: DIAG P3 trace lost 16 events",
            "580.200 kstuff-ng: DIAG P3 alive ms=580200 acquired=10843 trace=5411 mblk=1021 blk=2841 live=0 klog_out=2156 klog_drop=3333 file_out=249 file_drop=1949",
            "[+0000001ms][dlc_daemon][DEBUG] staged sprx absent: /data/kstuff-dlc/sprx/libSceAppContent.sprx (errno=2)",
            "[+0023256ms][dlc_daemon][DEBUG] PPSA30552: param.json not present in app0/user/appmeta/homebrew (errno=2)",
            "[+0024000ms][dlc_daemon][ERROR] sce_module merge attempt 1/5 failed for PPSA30552 in /mnt/sandbox/PPSA30552_000/app0 (errno=28: No space left on device)",
        ]
        s = analyze_logs.summarize_lines(sample)
        self.assertEqual(s["sessions"], 1)
        self.assertEqual(len(s["errors"]), 1)
        self.assertIn("sce_module merge attempt", s["errors"][0])
        self.assertEqual(len(s["layer1_drops_stalls"]), 4)
        self.assertEqual(len(s["layer1_fpkg"]), 1)

    def test_inspect_ac_pkg_retail_debug_and_aes_xts_keys(self):
        def build_ps5_pkg(path: str, signed_byte: int, cid: str, plain: bool, valid_passcode: bool):
            sb_off = 0x1000
            cnt_off = 0x2000
            table_off = 0x100
            entry_data_off = 0x200
            buf = bytearray(0x2300)
            buf[0:4] = b"\x7fFIH"
            buf[5] = signed_byte
            struct.pack_into("<Q", buf, 0x10, 0x10000)
            struct.pack_into("<Q", buf, 0x20, sb_off)
            struct.pack_into("<Q", buf, 0x28, 0x10000)
            struct.pack_into("<Q", buf, 0x58, cnt_off)
            struct.pack_into("<Q", buf, 0x60, 0x10000)

            struct.pack_into("<QQ", buf, sb_off, 2, 0x20130315)
            struct.pack_into("<H", buf, sb_off + 0x1C, 0x000D)
            struct.pack_into("<Q", buf, sb_off + 0x20, 0x10000)
            seed = b"PPRPLAIN-NOAUTH!" if plain else bytes(range(0x10, 0x20))
            buf[sb_off + 0x370 : sb_off + 0x380] = seed

            buf[cnt_off : cnt_off + 4] = b"\x7fCNT"
            struct.pack_into(">I", buf, cnt_off + 0x10, 1)
            struct.pack_into(">I", buf, cnt_off + 0x18, table_off)
            cid48 = cid.encode("ascii") + b"\x00" * 12
            buf[cnt_off + 0x40 : cnt_off + 0x70] = cid48

            struct.pack_into(">I", buf, cnt_off + table_off + 0x00, 0x00000010)
            struct.pack_into(">I", buf, cnt_off + table_off + 0x10, entry_data_off)
            struct.pack_into(">I", buf, cnt_off + table_off + 0x14, 0x60)

            if valid_passcode:
                msg = (
                    hashlib.sha3_256(b"\x00\x00\x00\x01").digest()
                    + hashlib.sha3_256(cid48).digest()
                    + b"0" * 32
                )
                ekpfs = hashlib.sha3_256(msg).digest()
                verifier = bytes(a ^ b for a, b in zip(hashlib.sha3_256(ekpfs).digest(), ekpfs))
            else:
                verifier = b"\xaa" * 32
            buf[cnt_off + entry_data_off + 0x40 : cnt_off + entry_data_off + 0x60] = verifier

            with open(path, "wb") as fp:
                fp.write(buf)

        with tempfile.TemporaryDirectory() as tmp:
            p_retail = os.path.join(tmp, "retail.pkg")
            p_aes = os.path.join(tmp, "aes.pkg")
            p_bad = os.path.join(tmp, "bad_pass.pkg")
            p_plain = os.path.join(tmp, "plain.pkg")

            build_ps5_pkg(p_retail, 0x80, "EP1004-PPSA38500_00-00000000PREORDER", False, False)
            build_ps5_pkg(p_aes, 0x00, "EP1004-PPSA38500_00-DEBUGAES00000001", False, True)
            build_ps5_pkg(p_bad, 0x00, "EP1004-PPSA38500_00-CUSTOMPW00000002", False, False)
            build_ps5_pkg(p_plain, 0x00, "EP1004-PPSA38500_00-DEBUGPLN00000003", True, True)

            r_retail = inspect_ac_pkg.inspect_pkg(p_retail)
            self.assertEqual(r_retail.kind, "ps5_retail_encrypted")
            self.assertEqual(r_retail.fih_signed_byte, 0x80)
            self.assertTrue(r_retail.outer_pfs_encrypted)
            self.assertEqual(r_retail.content_id, "EP1004-PPSA38500_00-00000000PREORDER")
            self.assertEqual(r_retail.entitlement_id, "00000000PREORDER")

            r_aes = inspect_ac_pkg.inspect_pkg(p_aes)
            self.assertEqual(r_aes.kind, "ps5_debug_aes_xts")
            self.assertTrue(r_aes.outer_pfs_encrypted)
            self.assertTrue(r_aes.default_passcode_ok)
            self.assertEqual(len(r_aes.xts_tweak_key_hex), 32)
            self.assertEqual(len(r_aes.xts_data_key_hex), 32)

            r_bad = inspect_ac_pkg.inspect_pkg(p_bad)
            self.assertEqual(r_bad.kind, "ps5_debug_aes_xts")
            self.assertFalse(r_bad.default_passcode_ok)
            self.assertIsNone(r_bad.xts_data_key_hex)

            r_plain = inspect_ac_pkg.inspect_pkg(p_plain)
            self.assertEqual(r_plain.kind, "ps5_debug_plain")
            self.assertFalse(r_plain.outer_pfs_encrypted)

            ini = inspect_ac_pkg.format_dlc_emu_ini([r_retail, r_retail])
            self.assertEqual(ini.count("[EP1004-PPSA38500_00-00000000PREORDER]"), 1)
            self.assertIn("entitlement=00000000PREORDER", ini)
            self.assertIn("type=PSAL", ini)

    def test_log_analyzer_captures_addcont_pkg_and_erofs_lines(self):
        sample = [
            "[+0000200ms][dlc_daemon][DEBUG] PPSA38500: addcont pkg -> EP1004-PPSA38500_00-00000000PREORDER kind=ps5_retail_encrypted fih_signed=0x80 sb_mode=0x000d outer_pfs_enc=1 (/user/addcont/PPSA38500/00000000PREORDER/ac.pkg)",
            "[+0000210ms][dlc_daemon][WARN] overlay skipped for PPSA38500 in /mnt/sandbox/PPSA38500_000/app0: app0 is read-only (EROFS); staying on Layer 1 native path",
        ]
        s = analyze_logs.summarize_lines(sample)
        self.assertEqual(len(s["layer2_mounts"]), 2)
        self.assertEqual(len(s["errors"]), 1)


if __name__ == "__main__":
    unittest.main()
