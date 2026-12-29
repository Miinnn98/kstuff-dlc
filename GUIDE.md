# Step-by-Step Guide: Building and Testing `kstuff-dlc` (PS5 14.00–14.42)

This guide explains how to build the unified full-source payload (`kstuff-dlc.elf`) and test every DLC format on a PlayStation 5 running firmware **14.00–14.42**.

---

## Repository Overview

1. **`layer1_kstuff/`** — Complete GPL-3.0 source of Layer 1 (`kstuff.elf`):
   - PS4 FPKGs & PS4 DLCs (native NPDRM / RifMgr)
   - PS5 plaintext FPKGs (`PPRPLAIN-NOAUTH!`, native A53)
   - PS5 AES-XTS encrypted FPKGs (`00..00` passcode, A53 key hook on `14.00–14.42`)
   - Async `fake<id>.rif/.idx` license restoration on load
   - Multi-slot P2 cleanup, GC/ASLR poison collision fix, and clean degradation when the key hook worker does not reply on `14.20–14.42`.
2. **`layer2_dlc_daemon/`** — Lightweight userland daemon (`dlc_daemon.elf`):
   - Scans `/user/app/<TITLE_ID>`, `/data/dlc/<TITLE_ID>`, and `/mnt/usb0..3/dlc/<TITLE_ID>`
   - Parses `param.json` and scans `eboot.bin` for 36-char Content IDs
   - Mounts `nullfs` overlays (`nmount(2)`) into `/app0` and atomically writes `dlc_emu.ini`.
3. **`launcher/`** — Multi-ELF launcher (`kstuff-dlc.elf`) embedding `kstuff.elf` and `dlc_daemon.elf` and dispatching both sequentially via local `elfldr` (`127.0.0.1:9021`).

> **Note:** On Windows without WSL2 or the PS5 SDK, download the prebuilt release (`kstuff-dlc.elf`) from [GitHub Releases](https://github.com/Miinnn98/kstuff-dlc/releases/latest) or build inside **WSL2 (Ubuntu 24.04)** / **Linux**.

---

## Step 1 — Set Up the Build Environment (WSL2 / Ubuntu 24.04)

On Windows, install Ubuntu 24.04 in WSL2 if needed:

```powershell
wsl --install -d Ubuntu-24.04
```

Inside Ubuntu 24.04 / Linux, install build tools and compile the pinned `ps5-payload-dev/sdk`:

```bash
sudo apt-get update
sudo apt-get install -y build-essential binutils clang-18 lld-18 llvm-18 nasm yasm git

export PATH="/usr/lib/llvm-18/bin:$PATH"
git clone https://github.com/ps5-payload-dev/sdk.git ~/sdk-src
git -C ~/sdk-src checkout --detach dfcd88c5b30c6afd60a8ee771e46fef23e6a6aa0
make -C ~/sdk-src DESTDIR=~/ps5-payload-sdk -j"$(nproc)" install
export PS5_PAYLOAD_SDK=~/ps5-payload-sdk
```

---

## Step 2 — Build `kstuff-dlc.elf` from Full Source

Clone recursively so `BearSSL` and `isa-l_crypto` submodules are present, then build everything:

```bash
git clone --recursive https://github.com/Miinnn98/kstuff-dlc.git
cd kstuff-dlc
make PS5_PAYLOAD_SDK=~/ps5-payload-sdk -j"$(nproc)"
```

Outputs:
- `layer1_kstuff/kstuff.elf`
- `layer2_dlc_daemon/build/dlc_daemon.elf`
- `launcher/build/kstuff-dlc.elf` (single unified payload)

---

## Step 3 — Stage Layer 2 Files on the PS5 (Only for Dumps / Unlockers)

If you only use installed FPKGs (PS4 or PS5), **no extra files are required** — Layer 1 handles them natively with **0 GB extra disk space**.

For folder dumps, `.ffpkg`, `.exfat`, or `PSAL`/`PSCONS` entitlement unlockers:
1. Copy the 3 `drakmor/dlc_emu` `.sprx` files (`libSceAppContent.sprx`, `libSceNpEntitlementAccess.sprx`, `libSceGameUpdate.sprx`) to `/data/kstuff-dlc/sprx/`.
2. If the game is a backport with a `fakelib` directory inside `/user/app/<TITLE_ID>/fakelib`, Layer 2 preserves it and mounts it before the `sce_module` overlay.
3. For folder-based DLCs, place `addcont*` directories (or 36-char Content ID directories) under `/data/dlc/<TITLE_ID>/` or `/mnt/usb0/dlc/<TITLE_ID>/`.

---

## Step 4 — Deploy and Run on PS5 (14.00–14.42)

1. Run your jailbreak on PS5 (`14.00–14.42`) until `elfldr` is listening on port `9021`.
2. *(Optional)* Start a `klogsrv` / `socat` listener to watch console logs in real time.
3. Send the unified payload:

```bash
socat -t 99999999 - TCP:<PS5_IP>:9021 < launcher/build/kstuff-dlc.elf
```

4. Check console logs / notifications:
   - `[kstuff-dlc] kstuff: dispatched ...`
   - `[kstuff-dlc] dlc_daemon: dispatched ...`
   - PS5 notification confirming `kstuff` FPKG patches are active (and license repair summary if missing `fake<id>.rif/.idx` entries were restored).

---

## Step 5 — Console Test Matrix

Test in this order to verify each layer independently:

1. **PS4 FPKG + PS4 DLC (`CUSA*`)**:
   - Launch the title. It runs through Layer 1's native kstuff path (Layer 2 skips `CUSA*` titles).
2. **PS5 Plaintext FPKG (`PPRPLAIN-NOAUTH!`)**:
   - Launch a plaintext FPKG and confirm it boots and mounts without extracting to SSD.
3. **PS5 Encrypted FPKG (AES-XTS, passcode `00..00`)**:
   - Install and launch an encrypted FPKG DLC. Verify in logs that the A53 key hook supplies keys natively with 0 GB duplication, and verify locked pre-installed DLCs unlock automatically after async license repair.
4. **Folder Dump / Entitlement Unlocker (`PSAL` / `PSCONS`)**:
   - Launch a folder-based title with DLCs in `/data/dlc/<TITLE_ID>/` or Content IDs embedded in `eboot.bin`, and verify the generated `dlc_emu.ini` unlocks the content in-game.
5. **Rest Mode**:
   - Enter Rest Mode with a game running, wake the console, and confirm both FPKGs and DLCs remain functional without a kernel panic (and plaintext stays active even if the key hook worker skips/times out).

---

## Step 6 — Run Host Unit Tests

```bash
python -m unittest discover -s tests -v
```
