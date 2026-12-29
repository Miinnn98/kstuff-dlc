"""Host unit & structural tests for kstuff-dlc (Layer 1 + Layer 2 + Launcher)."""

import os
import re
import unittest

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CONTENT_ID_RE = re.compile(r"^[A-Z]{2}[0-9]{4}-[A-Z]{4}[0-9]{5}_[0-9]{2}-[A-Z0-9_-]{16}$")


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
            "layer2_dlc_daemon/include/dlc_types.h",
            "layer2_dlc_daemon/include/ini_gen.h",
            "layer2_dlc_daemon/include/entitlement_scan.h",
            "layer2_dlc_daemon/include/overlay_plan.h",
            "layer2_dlc_daemon/include/param_json.h",
            "layer2_dlc_daemon/include/dlc_scanner.h",
            "layer2_dlc_daemon/include/shellcore_hook.h",
            "layer2_dlc_daemon/src/main.c",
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

    def test_layer1_clean_degradation_invariants(self):
        fpkg_patch = os.path.join(REPO_ROOT, "layer1_kstuff/src/fpkg/fpkg_patch.c")
        with open(fpkg_patch, "r", encoding="utf-8") as fp:
            src = fp.read()
        self.assertIn("result == FPKG_PATCH_FAILURE || result == FPKG_PATCH_NO_REPLY", src)

        shared_area = os.path.join(REPO_ROOT, "layer1_kstuff/src/uelf/shared_area.h")
        with open(shared_area, "r", encoding="utf-8") as fp:
            sa = fp.read()
        self.assertIn("SHARED_FPKG_CLEANUP_SLOTS", sa)
        self.assertIn("0xdeabc0ffee000000ull", sa)

    def test_content_id_pattern(self):
        self.assertRegex("UP0001-PPSA01234_00-DLC0000000000001", CONTENT_ID_RE)
        self.assertNotRegex("UP0001-PPSA01234_00-SHORT", CONTENT_ID_RE)

    def test_routing_rules(self):
        self.assertEqual(route_for_format("PS4_FPKG"), "NATIVE_KSTUFF")
        self.assertEqual(route_for_format("PS5_FPKG_PLAIN"), "NATIVE_KSTUFF")
        self.assertEqual(route_for_format("PS5_FPKG_AES_XTS"), "NATIVE_KSTUFF")
        self.assertEqual(route_for_format("FOLDER_OVERLAY"), "USERLAND_OVERLAY")
        self.assertEqual(route_for_format("ENTITLEMENT_ONLY"), "USERLAND_OVERLAY")


if __name__ == "__main__":
    unittest.main()
