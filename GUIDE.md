# Step-by-Step Guide: Building, Testing, and Collecting Debug Logs (`kstuff-dlc`, PS5 1.00–14.42)

This guide explains which release file to use for normal play vs. testing, how to build `kstuff-dlc` from source, how to test every DLC format on PlayStation 5 firmware **1.00–14.42**, and how to collect diagnostic logs for bug reports.

> **Which file do I download from Releases?**
> - **Normal / Everyday Use**: download **`kstuff-dlc.elf`** (standard build, file logging disabled).
> - **Testing / Bug Reports**: download **`kstuff-dlc-debug.elf`** (writes `/data/kstuff-dlc.log` and `/data/kstuff_p3.log`).
> - **Standalone Layers**: `kstuff.elf` (Layer 1 only) or `dlc_daemon.elf` (Layer 2 only).

---

## Repository Overview

1. **`layer1_kstuff/`** — Full GPL-3.0 source of Layer 1 (`kstuff.elf`, **1.00–14.42**):
   - PS4 FPKGs & PS4 DLCs (native NPDRM / RifMgr, `1.00–14.42`)
   - PS5 plaintext FPKGs (`PPRPLAIN-NOAUTH!`, native A53, `1.00–14.42`)
   - PS5 AES-XTS encrypted FPKGs (`00..00` passcode, A53 key hook on `14.00–14.42` retail)
   - Safe `KEEP_GATE` chained reuse on `14.20–14.42`, async `fake<id>.rif/.idx` license restoration, multi-slot P2 cleanup, GC/ASLR poison collision fix, and clean degradation when the key hook worker does not reply.
2. **`layer2_dlc_daemon/`** — Lightweight userland daemon (`dlc_daemon.elf`):
   - Scans `/user/app/<TITLE_ID>`, `/data/dlc/<TITLE_ID>`, and `/mnt/usb0..3/dlc/<TITLE_ID>`
   - Parses `param.json` and scans `eboot.bin` for 36-char Content IDs
   - Mounts `nullfs` overlays (`nmount(2)`) into `/app0` and atomically writes `dlc_emu.ini`
   - Includes a size-capped rotating debug logger (`/data/kstuff-dlc.log`).
3. **`launcher/`** — Multi-ELF launcher (`kstuff-dlc.elf` / `kstuff-dlc-debug.elf`) embedding both layers and dispatching them sequentially via local `elfldr` (`127.0.0.1:9021`).

> **Note:** On Windows without WSL2 or the PS5 SDK, download prebuilt release binaries (`kstuff-dlc.elf` and `kstuff-dlc-debug.elf`) from [GitHub Releases](https://github.com/Miinnn98/kstuff-dlc/releases/latest) or build inside **WSL2 (Ubuntu 24.04)** / **Linux**.

---

## Step 1 — Set Up the Build Environment (WSL2 / Ubuntu 24.04)

On Windows, install Ubuntu 24.04 in WSL2 if needed:

```powershell
wsl --install -d Ubuntu-24.04
```

Inside Ubuntu 24.04 / Linux, install build tools, compile the pinned `ps5-payload-dev/sdk`, and build SQLite 3.46.1 for PS5:

```bash
sudo apt-get update
sudo apt-get install -y build-essential binutils clang-18 lld-18 llvm-18 nasm yasm unzip curl git

export PATH="/usr/lib/llvm-18/bin:$PATH"
git clone https://github.com/ps5-payload-dev/sdk.git ~/sdk-src
git -C ~/sdk-src checkout --detach dfcd88c5b30c6afd60a8ee771e46fef23e6a6aa0
make -C ~/sdk-src DESTDIR=~/ps5-payload-sdk -j"$(nproc)" install
export PS5_PAYLOAD_SDK=~/ps5-payload-sdk

curl -LO https://www.sqlite.org/2024/sqlite-amalgamation-3460100.zip
unzip -q sqlite-amalgamation-3460100.zip
$PS5_PAYLOAD_SDK/bin/prospero-clang -O2 -fPIC -DSQLITE_THREADSAFE=1 -DSQLITE_OMIT_LOAD_EXTENSION \
  -c sqlite-amalgamation-3460100/sqlite3.c -o sqlite3.o
mkdir -p $PS5_PAYLOAD_SDK/target/user/homebrew/lib
$PS5_PAYLOAD_SDK/bin/prospero-ar rcs $PS5_PAYLOAD_SDK/target/user/homebrew/lib/libsqlite3.a sqlite3.o
cp sqlite-amalgamation-3460100/sqlite3.h $PS5_PAYLOAD_SDK/target/include/sqlite3.h
```

---

## Step 2 — Build Release and Debug Payloads

```bash
git clone --recursive https://github.com/Miinnn98/kstuff-dlc.git
cd kstuff-dlc

# Standard release payload (launcher/build/kstuff-dlc.elf)
make PS5_PAYLOAD_SDK=~/ps5-payload-sdk -j"$(nproc)"

# Debug payload with full Layer 1 + Layer 2 file logging (launcher/build/kstuff-dlc-debug.elf)
make debug PS5_PAYLOAD_SDK=~/ps5-payload-sdk -j"$(nproc)"
```

---

## Step 3 — Stage Layer 2 Files on the PS5 (Only for Dumps / Unlockers)

If you only use installed FPKGs (PS4 or PS5), **no extra files are required** — Layer 1 handles them natively with **0 GB extra disk space**.

For folder dumps, `.ffpkg`, `.exfat`, or `PSAL`/`PSCONS` entitlement unlockers:
1. Copy the 3 `drakmor/dlc_emu` `.sprx` files (`libSceAppContent.sprx`, `libSceNpEntitlementAccess.sprx`, `libSceGameUpdate.sprx`) to `/data/kstuff-dlc/sprx/`.
2. If the game is a backport with a `fakelib` directory inside `/user/app/<TITLE_ID>/fakelib`, Layer 2 preserves it and mounts it before the `sce_module` overlay.
3. For folder-based DLCs, place `addcont*` directories (or 36-char Content ID directories) under `/data/dlc/<TITLE_ID>/` or `/mnt/usb0/dlc/<TITLE_ID>/`.

---

## Step 4 — Deploy in Debug Mode & Capture Logs

1. Prepare your PS5 (`1.00–14.42`) until `elfldr` is listening on port `9021`.
2. *(Recommended)* Start a live `klog` capture on your PC before launching payloads or games:
   ```bash
   nc <PS5_IP> 3232 > klog.txt
   ```
3. Send **`kstuff-dlc-debug.elf`** (or create `/data/kstuff-dlc.debug` and send `kstuff-dlc.elf`):
   ```bash
   socat -t 99999999 - TCP:<PS5_IP>:9021 < launcher/build/kstuff-dlc-debug.elf
   ```
4. Verify in logs / notifications:
   - `[launcher][INFO] kstuff: dispatched ...`
   - `[launcher][INFO] dlc_daemon: dispatched ...`
   - `[dlc_daemon][INFO] Layer 2 active fw=0x... (debug=1, file_log=1)`
   - PS5 notification confirming `kstuff` FPKG patches are active (and license repair summary if missing `fake<id>.rif/.idx` entries were restored).

---

## Step 5 — Console Test Matrix

Test in this order to isolate each layer:

1. **PS4 FPKG + PS4 DLC (`CUSA*`)**:
   - Launch the title. Confirm it runs via Layer 1 (`dlc_daemon` logs `PS4 title stays on Layer 1 native kstuff path`).
2. **PS5 Plaintext FPKG (`PPRPLAIN-NOAUTH!`)**:
   - Launch a plaintext FPKG and confirm it boots without extracting to SSD.
3. **PS5 Encrypted FPKG (AES-XTS, passcode `00..00`)**:
   - Install and launch an encrypted FPKG DLC. Verify `A53 key hook for encrypted FPKGs verified` in `klog.txt` and check that previously locked DLCs unlock after async license repair.
4. **Folder Dump / Entitlement Unlocker (`PSAL` / `PSCONS`)**:
   - Launch a folder-based title with DLCs in `/data/dlc/<TITLE_ID>/` or Content IDs in `eboot.bin`. Verify `nmount(... -> /app0/..., ro=1) ok` and `wrote .../dlc_emu.ini` in `/data/kstuff-dlc.log`.
5. **Rest Mode**:
   - Enter Rest Mode with a game running, wake the console, and confirm FPKGs + DLCs remain functional without a kernel panic (and plaintext stays active even if the key hook worker skips/times out).

---

## Step 6 — Pull & Submit Logs for Bug Fixes

1. Connect to your PS5 over FTP and download:
   - **`/data/kstuff-dlc.log`** (and `/data/kstuff-dlc.log.1` if rotated) — Launcher + Layer 2 scanner, `nmount(nullfs)`, and `dlc_emu.ini` logs.
   - **`/data/kstuff_p3.log`** — Layer 1 kernel, UELF, FPKG, and FSELF diagnostic trace.
   - **`klog.txt`** — Live `klog` capture from Step 4.
2. Run the log analyzer on your PC to generate a clean summary:
   ```bash
   python scripts/analyze_logs.py kstuff-dlc.log kstuff_p3.log klog.txt
   ```
3. Open a **[Bug Report](https://github.com/Miinnn98/kstuff-dlc/issues/new?template=bug_report.yml)** on GitHub, include your PS5 firmware + Title ID + DLC format, paste the `analyze_logs.py` summary, and attach the full `.log` / `.txt` files.
