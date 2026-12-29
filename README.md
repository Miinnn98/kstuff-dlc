# kstuff-dlc (PS5 14.00–14.42)

Unified single-ELF payload combining native **kstuff** (Layer 1) and a lightweight, zero-bloat **universal DLC & overlay micro-daemon** (Layer 2) for PlayStation 5 firmwares **14.00–14.42**.

## Architecture

`kstuff-dlc.elf` uses a multi-ELF launcher (`launcher/`) so kernel/A53 hooks and userland overlay logic stay strictly isolated:

```text
kstuff-dlc.elf (launcher)
 ├── Layer 1: kstuff.elf (Native Kernel / UELF / A53)
 │    ├── PS4 FPKG + PS4 DLCs (native NPDRM / RifMgr, 0 GB extra)
 │    ├── PS5 FPKG plaintext (PPRPLAIN-NOAUTH!, native A53)
 │    ├── PS5 FPKG encrypted (AES-XTS passcode 00..00, A53 key hook)
 │    └── Startup fake<id>.rif/.idx restorer + clean worker degradation
 │
 └── Layer 2: dlc_daemon.elf (Minimal Userland DLC/Overlay Daemon)
      ├── SceShellCore launch hook -> nullfs overlay into /app0
      ├── Merges game fakelib + dlc_emu 3 .sprx + addcont* + dlc_emu.ini
      ├── Auto-generates dlc_emu.ini from folders & entitlement ID scan
      └── Keeps PS4 add-ons on native kstuff mount path
```

## Format Support Matrix (14.00–14.42)

| Format | Handler | Extra Disk Space |
|---|---|---|
| PS4 FPKG (`CUSA*`, `ac.pkg`) | Layer 1 (native kstuff) | 0 GB |
| PS5 FPKG plaintext (`PPRPLAIN-NOAUTH!`) | Layer 1 (native A53) | 0 GB |
| PS5 FPKG encrypted (AES-XTS, `00..00`) | Layer 1 (A53 key hook) | 0 GB |
| Dumps / Folders / `.ffpkg` / `.exfat` | Layer 2 (`nullfs` + `dlc_emu`) | 0 GB |
| Entitlement-only unlockers (`PSAL` / `PSCONS`) | Layer 2 (`dlc_emu.ini` + ID scan) | 0 GB |

## Building & Testing

See **[GUIDE.md](GUIDE.md)** for the full step-by-step build and PS5 14.00–14.42 testing walkthrough.

Requires a Linux/WSL environment with the [PS5 Payload SDK](https://github.com/ps5-payload-dev/sdk):

```bash
export PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk
# Place prebuilt kstuff.elf at launcher/prebuilt/kstuff.elf (built from kstuff-ng 14.00-14.42)
make
```

### Running Host Tests (Windows / Linux)

```bash
python -m unittest discover -s tests -v
```

## License & Credits

Licensed under **GPL-3.0**.

Built upon the work of:
- **sleirsgoevy** (original kstuff)
- **EchoStretch** (`kstuff-ng`)
- **mja00** (A53 encrypted FPKG/DLC key hook)
- **Pharaoh2k** (`kstuff-ng-p2k` fixes & license repair)
- **AsakuraFuuko** (12.00–13.60 A53 plaintext support)
- **drakmor** (`dlc_emu` `.sprx` & `dlc_emu.ini` specification)
- **SHARKSIT** (multi-ELF launcher pattern)
