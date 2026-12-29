# Step-by-Step Guide: Building and Testing `kstuff-dlc` (PS5 14.00–14.42)

This guide explains how to build the unified payload (`kstuff-dlc.elf`) and test every DLC format on a PlayStation 5 running firmware **14.00–14.42**.

---

## Repository Overview

1. **`launcher/`** — Multi-ELF launcher (`kstuff-dlc.elf`) that embeds and dispatches both layers sequentially via local `elfldr` (`127.0.0.1:9021`):
   - **Layer 1 (`prebuilt/kstuff.elf`)**: Native kernel / UELF / A53 engine (PS4 FPKGs, PS5 plaintext FPKGs, PS5 AES-XTS FPKGs with passcode `00..00`, and startup `fake<id>.rif/.idx` restoration).
   - **Layer 2 (`dlc_daemon.elf`)**: Lightweight userland daemon for `nullfs` overlays in `/app0`, `dlc_emu.ini` auto-generation, Content ID scanning, and loading the 3 `dlc_emu` `.sprx` modules.
2. **`tests/`** — Python host unit tests runnable on Windows or Linux.
3. **`.github/workflows/build.yml`** — CI workflow that compiles `dlc_daemon.elf` and `kstuff-dlc.elf` with `ps5-payload-dev/sdk`, runs host tests, and publishes GitHub Releases on `v*` tags.

> **Note:** On Windows without WSL2 or the PS5 SDK, you cannot compile PS5 `.elf` binaries directly on the host. Download the prebuilt release from [GitHub Releases](https://github.com/Miinnn98/kstuff-dlc/releases/latest) or build inside **WSL2 (Ubuntu 24.04)** / **Linux**.

---

## Step 1 — Set Up the Build Environment (WSL2 / Ubuntu 24.04)

On Windows, install Ubuntu 24.04 in WSL2 if needed:

```powershell
wsl --install -d Ubuntu-24.04
```

Inside Ubuntu 24.04 / Linux, install build tools and compile the pinned `ps5-payload-dev/sdk`:

```bash
sudo apt-get update
sudo apt-get install -y build-essential binutils clang-18 lld-18 llvm-18 git

export PATH="/usr/lib/llvm-18/bin:$PATH"
git clone https://github.com/ps5-payload-dev/sdk.git ~/sdk-src
git -C ~/sdk-src checkout --detach dfcd88c5b30c6afd60a8ee771e46fef23e6a6aa0
make -C ~/sdk-src DESTDIR=~/ps5-payload-sdk -j"$(nproc)" install
export PS5_PAYLOAD_SDK=~/ps5-payload-sdk
```

---

## Step 2 — Place Layer 1 (`kstuff.elf`) and Build `kstuff-dlc.elf`

1. `launcher/prebuilt/kstuff.elf` is already included for `14.00–14.42`. To swap it with your own `kstuff-ng` / `ElKerninoStuff` build:

```bash
cp /path/to/your/kstuff.elf launcher/prebuilt/kstuff.elf
```

2. Build both layers and the unified launcher:

```bash
make PS5_PAYLOAD_SDK=~/ps5-payload-sdk
```

Outputs:
- `layer2_dlc_daemon/build/dlc_daemon.elf`
- `launcher/build/kstuff-dlc.elf` (single unified payload)

---

## Step 3 — Stage Layer 2 Files on the PS5 (Only for Dumps / Unlockers)

If you only use installed FPKGs (PS4 or PS5), **no extra files are required** — Layer 1 handles them natively with **0 GB extra disk space**.

For folder dumps, `.ffpkg`, `.exfat`, or `PSAL`/`PSCONS` entitlement unlockers:
1. Copy the 3 `drakmor/dlc_emu` `.sprx` files (`libSceAppContent.sprx`, `libSceNpEntitlementAccess.sprx`, `libSceGameUpdate.sprx`) to your PS5 working directory (e.g., `/data/kstuff-dlc/sprx/`).
2. If the game is a backport with a `fakelib` directory, keep its path configured so the overlay planner mounts it before the `sce_module` overlay.
3. For folder-based DLCs, place `addcont*` directories under `/data/dlc/<TITLE_ID>/` or on USB storage.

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
   - PS5 notification confirming `kstuff` FPKG patches are active.

---

## Step 5 — Console Test Matrix

Test in this order to verify each layer independently:

1. **PS4 FPKG + PS4 DLC (`CUSA*`)**:
   - Launch the title. It must run through Layer 1's native kstuff path (Layer 2 automatically skips `CUSA*` titles).
2. **PS5 Plaintext FPKG (`PPRPLAIN-NOAUTH!`)**:
   - Launch a plaintext FPKG and confirm it boots and mounts without extracting to SSD.
3. **PS5 Encrypted FPKG (AES-XTS, passcode `00..00`)**:
   - Install and launch an encrypted FPKG DLC. Verify in logs that the A53 key hook supplies keys natively with 0 GB duplication.
4. **Folder Dump / Entitlement Unlocker (`PSAL` / `PSCONS`)**:
   - Launch a folder-based title with DLCs in `/data/dlc/<TITLE_ID>/` or unlockers in `dlc_emu.ini`, and verify the unlocked content appears in-game.
5. **Rest Mode**:
   - Enter Rest Mode with a game running, wake the console, and confirm both FPKGs and DLCs remain functional without a kernel panic.

---

## Step 6 — Run Host Unit Tests (Windows or Linux)

Before committing changes:

```bash
python -m unittest discover -s tests -v
```
