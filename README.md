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
  <a href="#debug-mode--collecting-test-logs">Debug &amp; Logs</a> &nbsp;·&nbsp;
  <a href="GUIDE.md">Testing Guide</a> &nbsp;·&nbsp;
  <a href="#building-from-source">Build</a>
</p>

---

**kstuff-dlc** is a full-source **GPL-3.0** project combining hardened native **kstuff** (Layer 1) and a lightweight, zero-bloat **universal DLC & overlay micro-daemon** (Layer 2) into a single ELF (`kstuff-dlc.elf`) for PlayStation 5 firmwares **14.00–14.42**.

Every release ships both **`kstuff-dlc.elf`** (standard release) and **`kstuff-dlc-debug.elf`** (full diagnostic logging for testers), compiled directly from source in CI.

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

1. Download **`kstuff-dlc.elf`** (or **`kstuff-dlc-debug.elf`** when testing/reporting bugs) and **`SHA256SUMS.txt`** from the [latest release](https://github.com/Miinnn98/kstuff-dlc/releases/latest).
2. Verify the checksum:
   ```bash
   sha256sum -c SHA256SUMS.txt --ignore-missing
   ```
3. Run your jailbreak on PS5 (`14.00–14.42`) until `elfldr` is listening on port `9021`.
4. Send the unified payload:
   ```bash
   socat -t 99999999 - TCP:<PS5_IP>:9021 < kstuff-dlc.elf
   ```

For the full walkthrough, see **[GUIDE.md](GUIDE.md)**.

## Debug Mode & Collecting Test Logs

If you are testing a build or hit an error, use **Debug Mode** so both layers record detailed diagnostics:

1. **Option A (Recommended):** Send **`kstuff-dlc-debug.elf`** instead of `kstuff-dlc.elf`.
   - Layer 1 enables `KSTUFF_OBS=1` + `KSTUFF_P3_FILE_LOG=1` and writes kernel/UELF/FPKG/FSELF traces to **`/data/kstuff_p3.log`**.
   - Launcher & Layer 2 enable `DLC_DEBUG=1` and write rotating timestamped logs (512 KB cap) to **`/data/kstuff-dlc.log`**.
2. **Option B (Runtime toggle on release ELF):** Create an empty marker file `/data/kstuff-dlc.debug` via FTP before sending `kstuff-dlc.elf` to enable `/data/kstuff-dlc.log` without switching ELFs.
3. *(Optional)* Capture live `klog` output from your PC before reproducing the issue:
   ```bash
   nc <PS5_IP> 3232 > klog.txt
   ```
4. Pull **`/data/kstuff-dlc.log`** and **`/data/kstuff_p3.log`** via FTP after testing, summarize them locally (optional):
   ```bash
   python scripts/analyze_logs.py kstuff-dlc.log kstuff_p3.log klog.txt
   ```
5. Open a **[Bug Report](https://github.com/Miinnn98/kstuff-dlc/issues/new?template=bug_report.yml)** and attach the log files or paste the `analyze_logs.py` summary.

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
