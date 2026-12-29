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
  <a href="#tester-verification-checklist-step-by-step">Tester Checklist</a> &nbsp;·&nbsp;
  <a href="#debug-mode--collecting-test-logs">Debug &amp; Logs</a> &nbsp;·&nbsp;
  <a href="#building-from-source">Build</a>
</p>

---

**kstuff-dlc** is a full-source **GPL-3.0** project combining hardened native **kstuff** (Layer 1) and a lightweight, zero-bloat **universal DLC & overlay micro-daemon** (Layer 2) into a single ELF (`kstuff-dlc.elf`) for PlayStation 5 firmwares **14.00–14.42**.

Every release ships both **`kstuff-dlc.elf`** (standard release) and **`kstuff-dlc-debug.elf`** (full diagnostic logging for testers), compiled directly from source in CI.

## Architecture

`kstuff-dlc.elf` uses a sequential multi-ELF launcher (`launcher/`) that dispatches both layers into separate processes via local `elfldr` (`127.0.0.1:9021`) with automatic connect retries, keeping kernel/A53 hooks strictly isolated from userland overlay logic:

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
      ├── Watches /mnt/sandbox/<TITLE_ID>_000/app0 dynamically (re-applies on relaunch)
      ├── Loads user dlc_emu.ini presets (PSCONS/PSAL) + scans eboot.bin & addcont*
      ├── Builds FreeBSD nmount(nullfs) overlays into live sandbox app0 (fakelib + .sprx + addcont*)
      ├── Atomically writes sandbox app0/dlc_emu.ini via temp file + rename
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

---

## Tester Verification Checklist (Step-by-Step)

*(Copy and share this section directly with testers to validate builds and collect usable logs.)*

### Before You Start
1. Download **`kstuff-dlc-debug.elf`** from the [latest release](https://github.com/Miinnn98/kstuff-dlc/releases/latest).
2. *(Only if testing folder dumps / unlockers)* Stage the 3 `drakmor/dlc_emu` `.sprx` files (`libSceAppContent.sprx`, `libSceNpEntitlementAccess.sprx`, `libSceGameUpdate.sprx`) into `/data/kstuff-dlc/sprx/`.
3. Jailbreak your PS5 (`14.00–14.42`) until `elfldr` is listening on port `9021`.
4. Start a live `klog` capture on your PC before loading the payload:
   ```bash
   nc <PS5_IP> 3232 > klog.txt
   ```
5. Send **`kstuff-dlc-debug.elf`**:
   ```bash
   socat -t 99999999 - TCP:<PS5_IP>:9021 < kstuff-dlc-debug.elf
   ```
6. Wait for the PS5 notification confirming FPKG patches are installed (plus any restored-license notification).

### Required Test Cases

| Test | What to Run | Exact Log Confirmation |
| :--- | :--- | :--- |
| **1. Layer 1 Firmware & Boot (`14.40` / `14.42`)** | Send `kstuff-dlc-debug.elf` via `elfldr` (`9021`) and wait for PS5 notification. | `klog.txt` shows `kstuff-ng: DIAG fwver=0x1440` (or `0x1442`), `FPKG patch installed successfully`, and `A53 key hook for encrypted FPKGs verified`; `kstuff-dlc.log` shows `Layer 2 active fw=0x14400000` (or `0x14420000`). |
| **2. PS4 FPKG + DLC** | Launch a `CUSA*` title with installed PS4 DLC (`ac.pkg`). | Game & DLC unlock natively via Layer 1; `kstuff-dlc.log` logs `PS4 sandbox CUSA... stays on Layer 1 native kstuff path`. |
| **3. PS5 Plaintext & Encrypted FPKG + License Repair** | Launch a `PPRPLAIN-NOAUTH!` FPKG and an AES-XTS encrypted FPKG DLC (`00..00`, including one installed before loading kstuff). | Both work with 0 GB copied to SSD; `klog.txt` shows `P2 keyed reserve` / `release` and `license: added ...` (or `already present`). |
| **4. Folder Dump / Unlocker (`addcont*` & `dlc_emu.ini`)** | Launch a `PPSA*` dump with `/data/dlc/<TITLE_ID>/addcont*` (or `dlc_emu.ini` preset) while `kstuff-dlc.log` is active. | `kstuff-dlc.log` logs `3/3 dlc_emu modules found`, `nmount(... -> /mnt/sandbox/<TITLE_ID>_000/app0/..., ro=1) ok`, `wrote .../dlc_emu.ini`, and `applied overlay for <TITLE_ID>`. |
| **5. Close, Relaunch & Rest Mode** | Close the `PPSA*` game, relaunch it, then test Suspend/Resume (Rest Mode) with a game running. | On close: `sandbox closed: <TITLE_ID>_000 (unmounting ...)`; on relaunch: fresh `applied overlay for <TITLE_ID>` without errors; on wake: no KP and FPKGs/DLCs stay active (`klog.txt` must not show `CRITICAL` or `rest mode is off`). |

### After Testing: Collect & Send Logs
1. Connect via FTP and download:
   - **`/data/kstuff-dlc.log`** (and `/data/kstuff-dlc.log.1` if present)
   - **`/data/kstuff_p3.log`**
   - **`klog.txt`** (from your PC)
2. Report your results via **[Bug Report](https://github.com/Miinnn98/kstuff-dlc/issues/new?template=bug_report.yml)** (include your PS5 firmware, Title ID, which of Tests 1–5 passed/failed, and attach all 3 log files).

---

## Debug Mode & Collecting Test Logs

High-risk diagnostic hooks enabled in **`kstuff-dlc-debug.elf`** (or by creating an empty `/data/kstuff-dlc.debug` file via FTP before sending `kstuff-dlc.elf`):

- **Launcher (`launcher/main.c`)**: logs embedded ELF validation, `127.0.0.1:9021` connection retries (5×200 ms), and exact `errno` on socket failure to `/data/kstuff-dlc.log`.
- **Layer 1 (`layer1_kstuff/`)**: enables `KSTUFF_OBS=1` + `KSTUFF_P3_FILE_LOG=1`, logging `/data/kstuff_p3.log` and `klog` traces for A53 key hook install/verify, `WORKERFAIL`, `P2 keyed` slot reserve/release, P2 cleanup races, and every `license:` add/skip reason.
- **Layer 2 (`layer2_dlc_daemon/`)**: logs firmware (`fw=0x...`), `3/3` `.sprx` staging status, `param.json` `titleId`/`contentId` validation, `eboot.bin` `encrypted_self` check, `addcont*` folder discoveries, `nmount(nullfs)` `src_exists`/`dst_exists`/`uid`/`errno`, and `dlc_emu.ini` write byte counts to rotating `/data/kstuff-dlc.log` (512 KB cap).

Triage collected logs locally in one command:
```bash
python scripts/analyze_logs.py kstuff-dlc.log kstuff_p3.log klog.txt
```

See **[GUIDE.md](GUIDE.md)** for full setup details.

## Repository Layout

```text
kstuff-dlc/
├── .github/
│   ├── ISSUE_TEMPLATE/bug_report.yml  # Structured tester bug report template
│   └── workflows/build.yml            # CI: C & Python tests + Release & Debug ELF builds
├── layer1_kstuff/                     # Full GPL-3.0 Layer 1 kstuff source + BearSSL/isa-l_crypto
├── layer2_dlc_daemon/                 # Minimal userland DLC/overlay daemon + rotating debug logger
├── launcher/                          # Multi-ELF launcher embedding Layer 1 + Layer 2
├── scripts/analyze_logs.py            # Log triage summary tool for bug reports
├── tests/                             # C host unit tests (test_layer2.c) + Python tests
├── GUIDE.md                           # Step-by-step build, testing & log collection guide
├── Makefile
└── LICENSE                            # GPL-3.0
```

## Building from Source

Requires Linux/WSL2 with `nasm`, `yasm`, `clang-18`, `lld-18`, and the [PS5 Payload SDK](https://github.com/ps5-payload-dev/sdk) (pinned commit `dfcd88c5b30c6afd60a8ee771e46fef23e6a6aa0`):

```bash
git clone --recursive https://github.com/Miinnn98/kstuff-dlc.git
cd kstuff-dlc
export PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk

# Release ELF (launcher/build/kstuff-dlc.elf)
make -j"$(nproc)"

# Debug ELF (launcher/build/kstuff-dlc-debug.elf)
make debug -j"$(nproc)"
```

### Host Unit Tests

```bash
python -m unittest discover -s tests -v
gcc -O2 -Wall -Wextra -Werror -Ilayer2_dlc_daemon/include \
  tests/test_layer2.c layer2_dlc_daemon/src/*.c -o /tmp/test_layer2 && /tmp/test_layer2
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
