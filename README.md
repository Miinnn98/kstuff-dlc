<p align="center">
  <h1 align="center">kstuff-dlc</h1>
  <p align="center">
    <strong>Unified PS5 14.00–14.42 Payload: Full-Source Native kstuff + Universal DLC &amp; Overlay Engine (GPL-3.0)</strong>
  </p>
</p>

<p align="center">
  <a href="https://github.com/Miinnn98/kstuff-dlc/releases/latest">
    <img src="https://img.shields.io/github/v/release/Miinnn98/kstuff-dlc?style=for-the-badge&color=a78bfa&labelColor=171b2b" alt="Latest Release">
  </a>
  <a href="https://github.com/Miinnn98/kstuff-dlc/actions/workflows/build.yml">
    <img src="https://img.shields.io/github/actions/workflow/status/Miinnn98/kstuff-dlc/build.yml?branch=main&style=for-the-badge&color=34d399&labelColor=171b2b" alt="Build Status">
  </a>
  <img src="https://img.shields.io/badge/PS5-14.00_to_14.42-67e8f9?style=for-the-badge&labelColor=171b2b" alt="PS5 14.00 to 14.42">
  <a href="LICENSE">
    <img src="https://img.shields.io/badge/license-GPL--3.0-c4b5fd?style=for-the-badge&labelColor=171b2b" alt="GPL-3.0 License">
  </a>
</p>

<p align="center">
  <a href="https://github.com/Miinnn98/kstuff-dlc/releases/latest"><strong>Download Release</strong></a> &nbsp;·&nbsp;
  <a href="#architecture">Architecture</a> &nbsp;·&nbsp;
  <a href="#format-support-matrix">Format Matrix</a> &nbsp;·&nbsp;
  <a href="GUIDE.md">Testing Guide</a> &nbsp;·&nbsp;
  <a href="#building-from-source">Build</a>
</p>

---

**kstuff-dlc** is a full-source **GPL-3.0** project combining hardened native **kstuff** (Layer 1) and a lightweight, zero-bloat **universal DLC & overlay micro-daemon** (Layer 2) into a single ELF (`kstuff-dlc.elf`) for PlayStation 5 firmwares **14.00–14.42**.

Every binary shipped in releases (`kstuff-dlc.elf`, `kstuff.elf`, `dlc_daemon.elf`) is compiled directly from source in CI with zero closed binaries.

## Architecture

`kstuff-dlc.elf` uses a sequential multi-ELF launcher (`launcher/`) that dispatches both layers into separate processes via local `elfldr` (`127.0.0.1:9021`), keeping kernel/A53 hooks strictly isolated from userland overlay logic:

```text
kstuff-dlc.elf (launcher)
 ├── Layer 1: layer1_kstuff/ -> kstuff.elf (Native Kernel / UELF / A53)
 │    ├── PS4 FPKG + PS4 DLCs (native NPDRM / RifMgr, 0 GB extra)
 │    ├── PS5 FPKG plaintext (PPRPLAIN-NOAUTH!, native A53)
 │    ├── PS5 FPKG encrypted (AES-XTS passcode 00..00, A53 key hook 14.00–14.42)
 │    ├── Hardened async fake<id>.rif/.idx license repair at startup
 │    ├── Multi-slot P2 cleanup + GC/ASLR poison collision fix
 │    └── Clean degradation on 14.20–14.42 if key hook does not reply (plaintext stays on)
 │
 └── Layer 2: layer2_dlc_daemon/ -> dlc_daemon.elf (Minimal Userland DLC/Overlay Daemon)
      ├── Scans /user/app/<TITLE_ID>, /data/dlc, and USB DLC directories
      ├── Parses param.json & scans eboot.bin for 36-char Content IDs
      ├── Builds FreeBSD nmount(nullfs) overlays into /app0 (fakelib + dlc_emu .sprx + addcont*)
      ├── Atomically writes dlc_emu.ini (PSAL / PSCONS) via temp file + rename
      └── Leaves PS4 titles (CUSA*) strictly on Layer 1 native kstuff mount paths
```

## Format Support Matrix

| Format | Handler | Extra Disk Space | Notes |
| :--- | :--- | :---: | :--- |
| **PS4 FPKG** (`CUSA*`, `ac.pkg`) | Layer 1 (`kstuff`) | 0 GB | Native NPDRM + RifMgr; untouched by Layer 2 |
| **PS5 FPKG Plaintext** (`PPRPLAIN-NOAUTH!`) | Layer 1 (`kstuff` A53) | 0 GB | Native A53 mount + async `fake<id>.rif` repair |
| **PS5 FPKG Encrypted** (AES-XTS, `00..00`) | Layer 1 (`kstuff` A53 hook) | 0 GB | Native A53 key hook without extracting to SSD |
| **Dumps / Folders / `.ffpkg` / `.exfat`** | Layer 2 (`dlc_daemon`) | 0 GB | `nmount(nullfs)` overlay in `/app0` + `dlc_emu` `.sprx` |
| **Entitlement Unlockers** (`PSAL` / `PSCONS`) | Layer 2 (`dlc_daemon`) | 0 GB | Auto-generated `dlc_emu.ini` + Content ID scan |

## Quick Start

1. Download **`kstuff-dlc.elf`** and **`SHA256SUMS.txt`** from the [latest release](https://github.com/Miinnn98/kstuff-dlc/releases/latest).
2. Verify the checksum:
   ```bash
   sha256sum -c SHA256SUMS.txt --ignore-missing
   ```
3. Run your jailbreak on PS5 (`14.00–14.42`) until `elfldr` is listening on port `9021`.
4. Send the unified payload:
   ```bash
   socat -t 99999999 - TCP:<PS5_IP>:9021 < kstuff-dlc.elf
   ```

For the full walkthrough (Layer 2 `.sprx` staging, `addcont*` folders, Rest Mode checks, and troubleshooting), see **[GUIDE.md](GUIDE.md)**.

## Repository Layout

```text
kstuff-dlc/
├── .github/workflows/build.yml   # CI: C & Python host tests + full-source PS5 build + Releases
├── layer1_kstuff/                # Full GPL-3.0 Layer 1 kstuff source + BearSSL/isa-l_crypto submodules
├── layer2_dlc_daemon/            # Minimal userland DLC/overlay daemon
│   ├── include/                  # dlc_types.h, ini_gen.h, entitlement_scan.h, overlay_plan.h, param_json.h, dlc_scanner.h, shellcore_hook.h
│   └── src/                      # main.c, ini_gen.c, entitlement_scan.c, overlay_plan.c, param_json.c, dlc_scanner.c, shellcore_hook.c
├── launcher/                     # Multi-ELF launcher embedding layer1 kstuff.elf + layer2 dlc_daemon.elf
├── tests/                        # C host unit tests (test_layer2.c) + Python invariant tests
├── GUIDE.md                      # Step-by-step build & PS5 testing guide
├── Makefile
└── LICENSE                       # GPL-3.0
```

## Building from Source

Requires Linux/WSL2 with `nasm`, `yasm`, `clang-18`, `lld-18`, and the [PS5 Payload SDK](https://github.com/ps5-payload-dev/sdk) (pinned commit `dfcd88c5b30c6afd60a8ee771e46fef23e6a6aa0`):

```bash
git clone --recursive https://github.com/Miinnn98/kstuff-dlc.git
cd kstuff-dlc
export PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk
make -j"$(nproc)"
```

### Host Unit Tests

```bash
python -m unittest discover -s tests -v
# And on Linux/WSL with gcc:
gcc -O2 -Wall -Wextra -Werror -Ilayer2_dlc_daemon/include tests/test_layer2.c layer2_dlc_daemon/src/ini_gen.c layer2_dlc_daemon/src/entitlement_scan.c layer2_dlc_daemon/src/overlay_plan.c layer2_dlc_daemon/src/param_json.c layer2_dlc_daemon/src/dlc_scanner.c layer2_dlc_daemon/src/shellcore_hook.c -o /tmp/test_layer2 && /tmp/test_layer2
```

## License & Credits

Licensed under **GPL-3.0** — see [LICENSE](LICENSE).

Built upon the open-source work of:
- **sleirsgoevy** — original `kstuff`
- **EchoStretch** — `kstuff-ng`
- **mja00** — A53 encrypted FPKG/DLC key hook & license restoration
- **Pharaoh2k** — `kstuff-ng-p2k` fixes & license repair auditing
- **AsakuraFuuko** — 12.00–13.60 A53 plaintext support
- **drakmor** — `dlc_emu` `.sprx` & `dlc_emu.ini` specification
- **SHARKSIT** — multi-ELF launcher pattern
