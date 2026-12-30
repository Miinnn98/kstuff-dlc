#!/usr/bin/env python3
"""Zero-extraction PS5/PS4 ac.pkg header inspector & debug AES-XTS key verifier.

Inspects PS5 (\\x7fFIH) and PS4 (\\x7fCNT) packages without decrypting or extracting
their outer PFS, classifies retail vs debug plaintext vs debug AES-XTS packages,
verifies the default 00..00 passcode AES-XTS key derivation (matching
layer1_kstuff/src/uelf/fpkg_key.c), and optionally emits a ready-to-use
dlc_emu.ini snippet for unlock-only / entitlement-based add-ons.
"""

from __future__ import annotations

import argparse
import hashlib
import hmac
import json
import os
import re
import struct
import sys
from dataclasses import asdict, dataclass

CONTENT_ID_RE = re.compile(r"^[A-Z]{2}[0-9]{4}-[A-Z]{4}[0-9]{5}_[0-9]{2}-[A-Z0-9_-]{16}$")
PLAIN_MARKER = b"PPRPLAIN-NOAUTH!"
CNT_ENTRY_KEYS_ID = 0x00000010
CNT_MAX_ENTRIES = 0x400


@dataclass
class PkgInspection:
    path: str
    file_size: int
    kind: str
    fih_signed_byte: int | None
    cnt_offset: int
    content_id: str
    title_id: str
    entitlement_id: str
    has_superblock: bool
    superblock_offset: int | None
    superblock_mode: int | None
    superblock_seed_hex: str | None
    outer_pfs_encrypted: bool
    has_cnt_verifier: bool
    default_passcode_ok: bool | None
    xts_tweak_key_hex: str | None
    xts_data_key_hex: str | None
    recommended_route: str


def _read_exact_at(fp, offset: int, size: int) -> bytes | None:
    if offset < 0 or size < 0:
        return None
    fp.seek(offset)
    data = fp.read(size)
    return data if len(data) == size else None


def derive_debug_aes_xts_keys(
    content_id_48: bytes,
    verifier_32: bytes,
    seed_16: bytes,
) -> tuple[bool, bytes | None, bytes | None]:
    """Exact Python mirror of layer1_kstuff/src/uelf/fpkg_key.c:fpkg_key_derive()."""
    if len(content_id_48) != 48 or len(verifier_32) != 32 or len(seed_16) != 16:
        raise ValueError("invalid input sizes for fpkg_key_derive")

    msg = (
        hashlib.sha3_256(b"\x00\x00\x00\x01").digest()
        + hashlib.sha3_256(content_id_48).digest()
        + (b"0" * 32)
    )
    ekpfs = hashlib.sha3_256(msg).digest()
    ekpfs_hash = hashlib.sha3_256(ekpfs).digest()
    computed_verifier = bytes(a ^ b for a, b in zip(ekpfs_hash, ekpfs))
    if computed_verifier != verifier_32:
        return False, None, None

    image_key = hmac.new(ekpfs, seed_16, hashlib.sha256).digest()
    seed_msg = b"\x01\x00\x00\x00" + seed_16
    keys = hmac.new(image_key, seed_msg, hashlib.sha256).digest()
    tweak_key = keys[:16]
    data_key = keys[16:32]
    return True, tweak_key, data_key


def _find_cnt_verifier(fp, file_size: int, cnt_off: int, cnt_hdr: bytes) -> bytes | None:
    entry_count = struct.unpack_from(">I", cnt_hdr, 0x10)[0]
    table_off = struct.unpack_from(">I", cnt_hdr, 0x18)[0]
    if entry_count == 0 or entry_count > CNT_MAX_ENTRIES:
        return None
    table_abs = cnt_off + table_off
    if table_abs + entry_count * 0x20 > file_size:
        return None

    for idx in range(entry_count):
        entry = _read_exact_at(fp, table_abs + idx * 0x20, 0x20)
        if entry is None:
            return None
        entry_id = struct.unpack_from(">I", entry, 0x00)[0]
        if entry_id != CNT_ENTRY_KEYS_ID:
            continue
        data_off = struct.unpack_from(">I", entry, 0x10)[0]
        data_sz = struct.unpack_from(">I", entry, 0x14)[0]
        if data_sz < 0x60:
            return None
        ver_abs = cnt_off + data_off + 0x40
        if ver_abs + 0x20 > file_size:
            return None
        return _read_exact_at(fp, ver_abs, 0x20)
    return None


def inspect_pkg(path: str) -> PkgInspection:
    file_size = os.path.getsize(path)
    if file_size < 0x64:
        raise ValueError(f"{path}: file too small ({file_size} bytes)")

    with open(path, "rb") as fp:
        head = _read_exact_at(fp, 0, min(file_size, 0x68))
        if head is None or len(head) < 0x64:
            raise ValueError(f"{path}: unreadable package header")

        is_fih = head[:4] == b"\x7fFIH"
        is_cnt = head[:4] == b"\x7fCNT"
        if not is_fih and not is_cnt:
            raise ValueError(f"{path}: unsupported magic {head[:4]!r}")

        fih_signed: int | None = None
        cnt_off = 0
        if is_fih:
            if len(head) < 0x60:
                raise ValueError(f"{path}: truncated FIH header")
            fih_signed = head[5]
            cnt_off = struct.unpack_from("<Q", head, 0x58)[0]
            if cnt_off >= (1 << 40) or cnt_off + 0x64 > file_size:
                raise ValueError(f"{path}: invalid FIH CNT offset 0x{cnt_off:x}")

        cnt_hdr = _read_exact_at(fp, cnt_off, 0x70 if cnt_off + 0x70 <= file_size else 0x64)
        if cnt_hdr is None or cnt_hdr[:4] != b"\x7fCNT":
            raise ValueError(f"{path}: missing \\x7fCNT header at 0x{cnt_off:x}")

        cid_raw = cnt_hdr[0x40:0x64]
        try:
            content_id = cid_raw.decode("ascii")
        except UnicodeDecodeError as exc:
            raise ValueError(f"{path}: non-ASCII Content ID at CNT+0x40") from exc
        if not CONTENT_ID_RE.match(content_id):
            raise ValueError(f"{path}: invalid Content ID {content_id!r}")

        title_id = content_id[7:16]
        entitlement_id = content_id[20:36]

        if not is_fih:
            return PkgInspection(
                path=path,
                file_size=file_size,
                kind="ps4_cnt",
                fih_signed_byte=None,
                cnt_offset=0,
                content_id=content_id,
                title_id=title_id,
                entitlement_id=entitlement_id,
                has_superblock=False,
                superblock_offset=None,
                superblock_mode=None,
                superblock_seed_hex=None,
                outer_pfs_encrypted=False,
                has_cnt_verifier=False,
                default_passcode_ok=None,
                xts_tweak_key_hex=None,
                xts_data_key_hex=None,
                recommended_route="layer1_native_kstuff",
            )

        sb_candidates: list[int] = []
        for off in (0x20, 0x28, 0x18):
            if off + 8 <= len(head):
                sb_candidates.append(struct.unpack_from("<Q", head, off)[0])
        sb_candidates.extend([0x10000, 0x1000, 0x2000, 0x4000])

        has_sb = False
        sb_off: int | None = None
        sb_mode: int | None = None
        sb_seed: bytes | None = None
        seen: set[int] = set()
        for cand in sb_candidates:
            if cand == 0 or cand == cnt_off or cand in seen or cand + 0x380 > file_size:
                continue
            seen.add(cand)
            sb = _read_exact_at(fp, cand, 0x380)
            if sb is None:
                continue
            ver, magic = struct.unpack_from("<QQ", sb, 0x00)
            block_sz = struct.unpack_from("<Q", sb, 0x20)[0]
            if ver == 2 and magic > 0x01332A0A and block_sz == 0x10000:
                has_sb = True
                sb_off = cand
                sb_mode = struct.unpack_from("<H", sb, 0x1C)[0]
                sb_seed = sb[0x370:0x380]
                break

        verifier = _find_cnt_verifier(fp, file_size, cnt_off, cnt_hdr)
        is_plain = (sb_seed == PLAIN_MARKER)
        default_ok: bool | None = None
        tweak_hex: str | None = None
        data_hex: str | None = None

        if fih_signed != 0:
            kind = "ps5_retail_encrypted"
            outer_enc = True
            route = "layer2_entitlement_fallback_or_retail_rif"
        elif is_plain:
            kind = "ps5_debug_plain"
            outer_enc = False
            route = "layer1_native_kstuff"
        else:
            kind = "ps5_debug_aes_xts"
            outer_enc = True
            route = "layer1_native_kstuff_a53_hook"
            if verifier is not None and sb_seed is not None:
                cid48 = content_id.encode("ascii") + b"\x00" * 12
                ok, tk, dk = derive_debug_aes_xts_keys(cid48, verifier, sb_seed)
                default_ok = ok
                if ok and tk is not None and dk is not None:
                    tweak_hex = tk.hex()
                    data_hex = dk.hex()

        return PkgInspection(
            path=path,
            file_size=file_size,
            kind=kind,
            fih_signed_byte=fih_signed,
            cnt_offset=cnt_off,
            content_id=content_id,
            title_id=title_id,
            entitlement_id=entitlement_id,
            has_superblock=has_sb,
            superblock_offset=sb_off,
            superblock_mode=sb_mode,
            superblock_seed_hex=sb_seed.hex() if sb_seed is not None else None,
            outer_pfs_encrypted=outer_enc,
            has_cnt_verifier=verifier is not None,
            default_passcode_ok=default_ok,
            xts_tweak_key_hex=tweak_hex,
            xts_data_key_hex=data_hex,
            recommended_route=route,
        )


def format_dlc_emu_ini(results: list[PkgInspection]) -> str:
    lines = ["; Generated by kstuff-dlc scripts/inspect_ac_pkg.py (zero-extraction header parse)"]
    seen: set[str] = set()
    for r in results:
        if r.content_id in seen:
            continue
        seen.add(r.content_id)
        lines.append(f"[{r.content_id}]")
        lines.append(f"entitlement={r.entitlement_id}")
        lines.append("type=PSAL")
        lines.append("")
    return "\n".join(lines)


def _collect_targets(paths: list[str]) -> list[str]:
    targets: list[str] = []
    for p in paths:
        if os.path.isdir(p):
            for root, _dirs, files in os.walk(p):
                for name in sorted(files):
                    if name.lower().endswith(".pkg"):
                        targets.append(os.path.join(root, name))
        else:
            targets.append(p)
    return targets


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Inspect PS5/PS4 ac.pkg headers without outer PFS extraction"
    )
    parser.add_argument("paths", nargs="+", help="Path(s) to .pkg files or directories containing ac.pkg")
    parser.add_argument("--json", action="store_true", help="Output JSON report")
    parser.add_argument("--emit-ini", action="store_true", help="Emit dlc_emu.ini PSAL entries")
    args = parser.parse_args(argv)

    targets = _collect_targets(args.paths)
    if not targets:
        print("error: no .pkg files found", file=sys.stderr)
        return 1

    results: list[PkgInspection] = []
    errors = 0
    for target in targets:
        try:
            results.append(inspect_pkg(target))
        except Exception as exc:
            errors += 1
            print(f"error: {exc}", file=sys.stderr)

    if args.emit_ini:
        print(format_dlc_emu_ini(results))
        return 0 if results and errors == 0 else 1

    if args.json:
        print(json.dumps([asdict(r) for r in results], indent=2))
        return 0 if results and errors == 0 else 1

    for r in results:
        signed_str = f"0x{r.fih_signed_byte:02x}" if r.fih_signed_byte is not None else "n/a"
        mode_str = f"0x{r.superblock_mode:04x}" if r.superblock_mode is not None else "n/a"
        print(f"{r.path}")
        print(
            f"  kind={r.kind} fih_signed={signed_str} outer_pfs_enc={int(r.outer_pfs_encrypted)} "
            f"sb_mode={mode_str} cnt_off=0x{r.cnt_offset:x}"
        )
        print(f"  content_id={r.content_id} title_id={r.title_id} entitlement={r.entitlement_id}")
        if r.default_passcode_ok is not None:
            print(
                f"  default_00_passcode_ok={int(r.default_passcode_ok)} "
                f"xts_tweak={r.xts_tweak_key_hex} xts_data={r.xts_data_key_hex}"
            )
        print(f"  route={r.recommended_route}")

    return 0 if results and errors == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
