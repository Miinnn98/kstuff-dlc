<p align="center">
  <h1 align="center">kstuff-dlc</h1>
  <p align="center">
    <strong>Unified PS5 1.00–14.42 Launcher: Full-Source Native kstuff + Lightweight DLC &amp; Overlay Engine (GPL-3.0)</strong>
  </p>
</p>

<p align="center">
  <a href="https://github.com/Miinnn98/kstuff-dlc/releases/latest">
    <img src="https://img.shields.io/badge/release-v0.6.5-a78bfa?style=for-the-badge&labelColor=171b2b" alt="Latest Release">
  </a>
  <a href="https://github.com/Miinnn98/kstuff-dlc/actions/workflows/build.yml">
    <img src="https://img.shields.io/badge/build-passing-34d399?style=for-the-badge&labelColor=171b2b" alt="Build Status">
  </a>
  <img src="https://img.shields.io/badge/PS5-1.00_to_14.42-67e8f9?style=for-the-badge&labelColor=171b2b" alt="PS5 1.00 to 14.42">
  <a href="LICENSE">
    <img src="https://img.shields.io/badge/license-GPL--3.0-c4b5fd?style=for-the-badge&labelColor=171b2b" alt="GPL-3.0 License">
  </a>
</p>

<p align="center">
  <a href="#which-file-should-i-download"><strong>Which File to Download?</strong></a> &nbsp;·&nbsp;
  <a href="#firmware-support-matrix-1001442">Firmware Matrix</a> &nbsp;·&nbsp;
  <a href="#architecture">Architecture</a> &nbsp;·&nbsp;
  <a href="#format-support-matrix">Formats</a> &nbsp;·&nbsp;
  <a href="#tester-verification-checklist-step-by-step">Tester Checklist</a> &nbsp;·&nbsp;
  <a href="#building-from-source">Build</a>
</p>

---

**kstuff-dlc** is a full-source **GPL-3.0** project that packages hardened native **kstuff** (Layer 1) and a lightweight, zero-bloat **userland DLC & overlay micro-daemon** (Layer 2) behind a single ~700 ms launcher (`kstuff-dlc.elf`) for PlayStation 5 firmwares **1.00–14.42**.

Every release is compiled directly from source in GitHub Actions. Always grab the [latest release (`v0.6.4`+)](https://github.com/Miinnn98/kstuff-dlc/releases/latest) *(note: `v0.6.3` was superseded by `v0.6.4`)*.

## Which File Should I Download?

Go to **[Releases](https://github.com/Miinnn98/kstuff-dlc/releases/latest)** and pick the asset that matches what you want to do:

| Release File | Who Is It For? | What It Does |
| :--- | :--- | :--- |
| **`kstuff-dlc.elf`** | **Normal / Everyday Users** *(Recommended)* | **Standard unified build.** Dispatches Layer 1 (`kstuff`) + Layer 2 (`dlc_daemon`) with file logging off (`DLC_DEBUG=0`, `KSTUFF_OBS=0`, `KSTUFF_P3_FILE_LOG=0`). Fastest, cleanest option for daily play. |
| **`kstuff-dlc-debug.elf`** | **Testers & Bug Reports** | **Diagnostic unified build.** Same features as `kstuff-dlc.elf`, plus full rotating file logs (`/data/kstuff-dlc.log` and `/data/kstuff_p3.log`) for testing new firmwares (`1.00–14.42`) or reporting bugs. |
| **`kstuff.elf`** | Advanced / Standalone Layer 1 | Layer 1 only (native `kstuff`, no Layer 2 DLC/overlay daemon). |
| **`dlc_daemon.elf`** | Advanced / Standalone Layer 2 | Layer 2 only (userland DLC/overlay daemon, requires `kstuff` already running). |
| **`SHA256SUMS.txt`** | Verification | SHA-256 checksums for all 4 ELF files in the release. |

### Quick Start (Normal Users)
1. Download **`kstuff-dlc.elf`** from [Releases](https://github.com/Miinnn98/kstuff-dlc/releases/latest).
2. Send it to your PS5's `elfldr` on port `9021` (e.g. `socat -t 99999999 - TCP:<PS5_IP>:9021 < kstuff-dlc.elf`).
3. Wait for the PS5 notification confirming FPKG patches are installed.
   - **Using installed PS4/PS5 FPKGs only?** You're done — no extra files needed.
   - **Using folder dumps / `.ffpkg` / `.exfat` / `dlc_emu` unlockers?** Place the 3 `drakmor/dlc_emu` `.sprx` files (`libSceAppContent.sprx`, `libSceNpEntitlementAccess.sprx`, `libSceGameUpdate.sprx`) into `/data/kstuff-dlc/sprx/` and your DLC folders under `/data/dlc/<TITLE_ID>/` (or `/mnt/usb0/dlc/<TITLE_ID>/`).

*(Want to help test on your firmware? Use **`kstuff-dlc-debug.elf`** and follow the [Tester Verification Checklist](#tester-verification-checklist-step-by-step) below.)*

---

## Firmware Support Matrix (`1.00–14.42`)

Layer 1 includes all **74 kernel offset tables** and **72 A53 FPKG profiles** from `1.00` through `14.42`, and Layer 2 (`dlc_daemon`) is firmware-independent.

| PS5 Firmware Range | A53 FPKG Backend | PS4 FPKG + PS5 Plaintext FPKG | PS5 AES-XTS Encrypted FPKG Key Hook | Layer 2 (`dlc_daemon`) | Verification Status |
| :--- | :--- | :---: | :---: | :---: | :--- |
| **`1.00–11.40`** | `SDBGP` / `WRITE_MEMORY` | Supported | — | Supported | Supported in code · community logs welcome |
| **`11.60–13.60`** | `GET_MSGBUF` far-write | Supported | — | Supported | Supported in code · community logs welcome |
| **`14.00–14.10`** | `GET_MSGBUF` far-write | Supported | Supported (Retail) | Supported | Supported in code · community logs welcome |
| **`14.20–14.23`** | `alias-L2` + `KEEP_GATE` | Supported | Supported (Retail) | Supported | Supported in code · community logs welcome |
| **`14.40`** | `alias-L2` + `KEEP_GATE` | **Verified** | **Verified (Retail)** | **Verified** | **Hardware-verified (`v0.6.4`)**: `5.87s` cold / `7.34s` Rest Mode wake / `~1ms` idle Layer 2 / `0` errors |
| **`14.42`** | `alias-L2` + `KEEP_GATE` | Supported | Supported (Retail) | Supported | Supported in code · community logs welcome |

> **Compatibility-first defaults:** `KSTUFF_ALIAS_RACE_COPY_SIZE` is kept at the safe `0x171140` default across `14.20–14.42` (with `KEEP_GATE` chained reuse and automatic stock dispatch rollback on any failure) so Rest Mode stability is never traded for aggressive race timings.

---

## Architecture

`kstuff-dlc.elf` uses a sequential multi-ELF launcher (`launcher/`) that dispatches both layers into **two separate processes** via local `elfldr` (`127.0.0.1:9021`) with automatic connect retries and then exits — keeping kernel/A53 hooks strictly isolated from userland overlay logic:

```text
kstuff-dlc.elf (launcher, ~700 ms, exits after dispatch)
 ├── Layer 1: layer1_kstuff/ -> kstuff.elf (Native Kernel / UELF / A53, 1.00–14.42)
 │    ├── PS4 FPKG + PS4 DLCs (native NPDRM / RifMgr, 0 GB extra)
 │    ├── PS5 FPKG plaintext (PPRPLAIN-NOAUTH!, native A53, 1.00–14.42)
 │    ├── PS5 FPKG encrypted (AES-XTS passcode 00..00, A53 key hook 14.00–14.42 retail)
 │    ├── Safe KEEP_GATE reuse on 14.20–14.42 (automatic stock restore on any error)
 │    ├── Hardened async fake<id>.rif/.idx license repair at startup
 │    ├── Multi-slot P2 cleanup + GC/ASLR poison collision fix
 │    └── Clean degradation on 14.20–14.42 if key hook does not reply (plaintext stays on)
 │
 └── Layer 2: layer2_dlc_daemon/ -> dlc_daemon.elf (Minimal Userland DLC/Overlay Daemon)
      ├── Watches /mnt/sandbox/<TITLE_ID>_000/app0 dynamically (re-applies on relaunch)
      ├── Skips eboot.bin scans when no dlc_emu .sprx, dlc_root, or presets exist (~1 ms idle)
      ├── Loads user dlc_emu.ini presets (PSCONS/PSAL) + scans eboot.bin & addcont*
      ├── Builds non-destructive FreeBSD nmount(nullfs) overlays into live sandbox app0
      ├── Atomically writes sandbox app0/dlc_emu.ini via temp file + rename
      └── Leaves PS4 titles (CUSA*) strictly on Layer 1 native kstuff mount paths
```

## Format Support Matrix

| Format | Handler | Extra Disk Space | Notes |
| :--- | :--- | :---: | :--- |
| **PS4 FPKG** (`CUSA*`, `ac.pkg`) | Layer 1 (`kstuff`) | 0 GB | Native NPDRM + RifMgr; untouched by Layer 2 |
| **PS5 FPKG Plaintext** (`PPRPLAIN-NOAUTH!`) | Layer 1 (`kstuff` A53) | 0 GB | Native A53 mount (`1.00–14.42`) + async `fake<id>.rif` repair |
| **PS5 FPKG Encrypted** (AES-XTS, `00..00`) | Layer 1 (`kstuff` A53 hook) | 0 GB | Native A53 key hook (`14.00–14.42` retail) without extracting to SSD |
| **Dumps / Folders / `.ffpkg` / `.exfat`** | Layer 2 (`dlc_daemon`) | 0 GB | `nmount(nullfs)` overlay in `/app0` + `dlc_emu` `.sprx` |
| **Entitlement Unlockers** (`PSAL` / `PSCONS`) | Layer 2 (`dlc_daemon`) | 0 GB | Auto-generated `dlc_emu.ini` + Content ID scan |

---

## Tester Verification Checklist (Step-by-Step)

*(Help us verify all firmwares from `1.00` to `14.42` — especially `1.00–13.60`, `14.00–14.23`, and `14.42`!)*

### Before You Start
1. Download **`kstuff-dlc-debug.elf`** (the **testing/debug** asset) from the [latest release](https://github.com/Miinnn98/kstuff-dlc/releases/latest).
2. *(Optional — only if testing folder dumps / unlockers)* Stage the 3 `drakmor/dlc_emu` `.sprx` files (`libSceAppContent.sprx`, `libSceNpEntitlementAccess.sprx`, `libSceGameUpdate.sprx`) into `/data/kstuff-dlc/sprx/`.
3. Prepare your PS5 (`1.00–14.42`) until `elfldr` is listening on port `9021`.
4. *(Recommended)* Start a live `klog` capture on your PC before sending the ELF:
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
| **1. Layer 1 Firmware & Boot (`1.00–14.42`)** | Send `kstuff-dlc-debug.elf` via `elfldr` (`9021`) and wait for PS5 notification. | `kstuff_p3.log` / `klog.txt` shows `=== kstuff session start fw=0x... ===`, `install_patch finished rc=...`, and `FPKG patch installed successfully` (plus `A53 key hook for encrypted FPKGs verified` on `14.00–14.42`); `kstuff-dlc.log` shows `Layer 2 active fw=0x...`. |
| **2. PS4 FPKG + DLC** | Launch a `CUSA*` title with installed PS4 DLC (`ac.pkg`). | Game & DLC unlock natively via Layer 1; `kstuff-dlc.log` logs `PS4 sandbox CUSA... stays on Layer 1 native kstuff path`. |
| **3. PS5 Plaintext & Encrypted FPKG + License Repair** | Launch a `PPRPLAIN-NOAUTH!` FPKG (any `1.00–14.42`) and, on `14.00–14.42`, an AES-XTS encrypted FPKG DLC (`00..00`). | Works with 0 GB copied to SSD; `kstuff_p3.log` shows `P2` clean (`last_fail=0x0`) and `license: added ...` (or `already present`). |
| **4. Folder Dump / Unlocker (`addcont*` & `dlc_emu.ini`)** | Launch a `PPSA*` dump with `/data/dlc/<TITLE_ID>/addcont*` (or `dlc_emu.ini` preset) while `kstuff-dlc.log` is active. | `kstuff-dlc.log` logs `3/3 dlc_emu modules found`, `nmount(... -> /mnt/sandbox/<TITLE_ID>_000/app0/..., ro=1) ok`, `wrote .../dlc_emu.ini`, and `applied overlay for <TITLE_ID>`. |
| **5. Close, Relaunch & Rest Mode** | Close the `PPSA*` game, relaunch it, then test Suspend/Resume (Rest Mode) with a game running. | On close: `sandbox closed: <TITLE_ID>_000 (unmounting ...)`; on relaunch: fresh apply without errors; on wake: `request=0x1 confirmed` and FPKGs/DLCs stay active (no `CRITICAL` or `request=0x1 denied`). |

### After Testing: Collect & Send Logs
1. Connect via FTP and download:
   - **`/data/kstuff-dlc.log`** (and `/data/kstuff-dlc.log.1` if present)
   - **`/data/kstuff_p3.log`** (and `/data/kstuff_p3.log.1` if rotated)
   - **`klog.txt`** (if captured on PC)
2. Report your results via **[Bug Report & Test Log](https://github.com/Miinnn98/kstuff-dlc/issues/new?template=bug_report.yml)** — include your PS5 firmware, Title ID, which of Tests 1–5 passed/failed, and attach the log files.

---

## Debug Mode & Analyzing Test Logs

Diagnostic hooks enabled in **`kstuff-dlc-debug.elf`** (or by creating an empty `/data/kstuff-dlc.debug` file via FTP before sending `kstuff-dlc.elf`):

- **Launcher (`launcher/main.c`)**: logs embedded ELF validation, `127.0.0.1:9021` connection retries (5×200 ms), and exact `errno` on socket failure to `/data/kstuff-dlc.log`.
- **Layer 1 (`layer1_kstuff/`)**: enables `KSTUFF_OBS=1` + `KSTUFF_P3_FILE_LOG=1`, logging `/data/kstuff_p3.log` (2 MiB rotating) and `klog` traces for A53 install/key hook, `KEEP_GATE`, Rest Mode `app swap` settle timings, `P2`/`P3` counters, and `license:` add/skip reasons.
- **Layer 2 (`layer2_dlc_daemon/`)**: logs firmware (`fw=0x...`), `3/3` `.sprx` staging status, `param.json` `titleId`/`contentId`, `eboot.bin` scan/skip, `addcont*` discoveries, `nmount(nullfs)` status, and `dlc_emu.ini` writes to rotating `/data/kstuff-dlc.log` (512 KB cap).

Triage collected logs locally in one command:
```bash
python scripts/analyze_logs.py kstuff-dlc.log kstuff_p3.log klog.txt
```

See **[GUIDE.md](GUIDE.md)** for full build and testing details.

## Repository Layout

```text
kstuff-dlc/
├── .github/
│   ├── ISSUE_TEMPLATE/bug_report.yml  # Structured tester & bug report template
│   └── workflows/build.yml            # CI: C & Python tests + Release & Debug ELF builds
├── layer1_kstuff/                     # Full GPL-3.0 Layer 1 kstuff source (1.00–14.42) + BearSSL/isa-l_crypto
├── layer2_dlc_daemon/                 # Minimal userland DLC/overlay daemon + rotating debug logger
├── launcher/                          # Multi-ELF launcher embedding Layer 1 + Layer 2
├── scripts/analyze_logs.py            # Log triage summary tool for test & bug reports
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
- **Fenix46 (Emanuele Scarlata / ElNino-Devs)** — `kstuff-ng-14.xx` / `ElKerninoStuff`, 14.xx kernel/A53 bring-up, testing & collaboration
- **mja00** — A53 encrypted FPKG/DLC key hook & license restoration
- **Pharaoh2k** — `kstuff-ng-p2k` fixes & license repair auditing
- **AsakuraFuuko** — 12.00–13.60 A53 plaintext support
- **drakmor** — `dlc_emu` `.sprx` & `dlc_emu.ini` specification
- **SHARKSIT** — multi-ELF launcher pattern
