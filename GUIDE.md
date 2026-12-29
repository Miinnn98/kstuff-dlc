# Guía paso a paso: Cómo compilar y probar `kstuff-dlc` (PS5 14.00–14.42)

Esta guía explica cómo compilar el payload unificado (`kstuff-dlc.elf`) y probar cada formato de DLC en una PS5 en firmware **14.00–14.42**.

---

## Qué incluye el repositorio hoy

1. **`launcher/`** — Launcher multi-ELF (`kstuff-dlc.elf`) que embebe y arranca secuencialmente:
   - **Capa 1 (`prebuilt/kstuff.elf`)**: Motor nativo en kernel/UELF/A53 (FPKGs PS4, FPKGs PS5 plaintext, FPKGs PS5 AES-XTS passcode `00..00`, restaurador de `fake<id>.rif/.idx`).
   - **Capa 2 (`dlc_daemon.elf`)**: Micro-daemon en userland para overlays `nullfs` en `/app0`, generación de `dlc_emu.ini`, escaneo de Content IDs y carga de las 3 `.sprx` de `dlc_emu`.
2. **`tests/`** — Suite de tests unitarios en Python ejecutables en Windows o Linux.
3. **`.github/workflows/build.yml`** — CI que compila `dlc_daemon.elf` con `ps5-payload-dev/sdk` y ejecuta los tests.

> **Importante:** En Windows sin WSL/SDK no se puede compilar el `.elf` de PS5 localmente; usa **WSL2 (Ubuntu 24.04)**, **Linux**, o descarga el artefacto `dlc_daemon.elf` desde **GitHub Actions**.

---

## Paso 1 — Preparar el entorno de compilación (WSL2 / Ubuntu 24.04)

En Windows, si quieres compilar localmente:

```powershell
wsl --install -d Ubuntu-24.04
```

Dentro de Ubuntu 24.04 / Linux:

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

## Paso 2 — Colocar Capa 1 (`kstuff.elf`) y compilar `kstuff-dlc.elf`

1. Obtén o compila tu `kstuff.elf` para **14.00–14.42** (por ejemplo desde tu build de `kstuff-ng` / `ElKerninoStuff` con soporte AES-XTS en A53).
2. Cópialo dentro de `launcher/prebuilt/kstuff.elf`:

```bash
mkdir -p launcher/prebuilt
cp /ruta/a/tu/kstuff.elf launcher/prebuilt/kstuff.elf
```

3. Compila todo el proyecto:

```bash
make PS5_PAYLOAD_SDK=~/ps5-payload-sdk
```

Esto genera:
- `layer2_dlc_daemon/build/dlc_daemon.elf`
- `launcher/build/kstuff-dlc.elf` (el ELF único final).

---

## Paso 3 — Preparar los archivos de Capa 2 en la PS5 (solo si usas dumps/unlockers)

Si solo usas FPKGs instalados (PS4 o PS5), **no necesitas archivos extra** (Capa 1 los monta con 0 GB extra).

Para dumps en carpeta, `.ffpkg`, `.exfat` o unlockers `PSAL`/`PSCONS`:
1. Coloca las 3 `.sprx` de `drakmor/dlc_emu` (`libSceAppContent.sprx`, `libSceNpEntitlementAccess.sprx`, `libSceGameUpdate.sprx`) en tu directorio de trabajo en PS5 (p. ej. `/data/kstuff-dlc/sprx/`).
2. Si el juego es un backport con carpeta `fakelib`, mantén su ruta configurada para que el planner la monte antes del overlay de `sce_module`.
3. Para DLCs en carpeta, coloca los directorios `addcont*` en `/data/dlc/<TITLE_ID>/` o en USB.

---

## Paso 4 — Enviar y probar en la PS5 (14.00–14.42)

1. Ejecuta el jailbreak habitual en tu PS5 14.00–14.42 hasta tener el cargador de payloads activo (puerto `9021` con `elfldr`).
2. (Opcional pero recomendado) Abre un listener de `klogsrv` / `socat` para ver los logs en tiempo real.
3. Envía el payload único:

```bash
socat -t 99999999 - TCP:<IP_DE_TU_PS5>:9021 < launcher/build/kstuff-dlc.elf
```

4. Comprueba en consola / logs:
   - `[kstuff-dlc] kstuff: spawned ...`
   - `[kstuff-dlc] dlc_daemon: spawned ...`
   - Notificación de PS5 confirmando que el parche FPKG de `kstuff` está listo.

---

## Paso 5 — Matriz de pruebas recomendada en consola

Prueba en este orden para aislar cada capa:

1. **PS4 FPKG + DLC PS4 (`CUSA*`)**:
   - Lanza el juego. Debe cargar por la ruta nativa de Capa 1 (Capa 2 ignora `CUSA*` automáticamente).
2. **PS5 FPKG plaintext (`PPRPLAIN-NOAUTH!`)**:
   - Lanza un FPKG plaintext. Verifica que arranca y reconoce el contenido sin extraer nada al SSD.
3. **PS5 FPKG cifrado (AES-XTS, passcode `00..00`)**:
   - Instala y lanza un DLC FPKG cifrado. Verifica en el log que el hook A53 entrega la clave sin duplicar archivos.
4. **Dump en carpeta / Unlocker (`PSAL` / `PSCONS`)**:
   - Lanza un juego en carpeta con DLCs en `/data/dlc/<TITLE_ID>/` o unlockers en `dlc_emu.ini`. Verifica que el contenido aparece desbloqueado dentro del juego.
5. **Rest Mode**:
   - Pon la PS5 en reposo con el juego abierto, despiértala y comprueba que tanto los FPKGs como los DLCs siguen activos sin kernel panic.

---

## Paso 6 — Ejecutar tests en PC (Windows o Linux)

Antes de cada cambio o commit:

```bash
python -m unittest discover -s tests -v
```
