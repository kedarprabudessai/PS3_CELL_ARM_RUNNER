# PS3 Cell ARM Runner (Cell ARM Lab)

An ARM64 Android PlayStation 3 emulator and runtime featuring a PowerPC64 PPE/VMX interpreter, multi-threaded LV2/PPU scheduler, HLE PS3 system services (`cellGcmSys`, `cellSysutil`, `cellSync2`, `cellAudio`, `sys_fs`), multi-extent ISO 9660 disc reader, and a 256 MiB RSX 2D/3D software rasterizer.

**[Developer Guide](DEVELOPMENT.md)** · **[Android Launcher & Build Guide](dusk/external/launcher/README.md)** · **[Device Tests](dusk/external/STARTUP.md)** · **[Roadmap](ROADMAP.md)**

## Cell ARM Lab 0.6.8

[Signed Android build](releases/Cell-ARM-Lab-0.6.8-arm64.apk) · [Checksums](releases/SHA256SUMS) · [Test and handoff notes](DEVELOPMENT.md)

The current APK uses an independent Vulkan compute shader for 720p framebuffer conversion. The CPU still draws triangles, now with perspective-correct texture coordinates and interpolated vertex colors. This build also includes VMX `stvebx`, corrected NV40 register decoding, analog touch and a counter that counts only posted frames. It incorporates [earlier project work through 100b842](https://github.com/kedarprabudessai/PS3_CELL_ARM_RUNNER/commit/100b842).

On the Zenfone Max Pro M1 the opening airport scene now shows animated characters and readable subtitles. Fixes include conditional shader writes, independent address registers, byte bone indices, contiguous draw spans and NV40 depth, alpha and blend state. The police scene shows recognizable poses, but a later close-up still stretches an officer mesh, uniforms have patchy textures and the sky and vehicles are overbright. Lighting, material rendering, silent audio and low frame rates remain open issues. Older figures below use a different counter.

The Adreno 509 passed the 921,600-pixel framebuffer comparison. A separate Vulkan compute test matched all 920,320 samples for two overlapping triangles. The game still uses the software rasterizer. See [validation and build flags](DEVELOPMENT.md#068-rsx-validation).

To test a disc, import the local ISO and its matching prepared PowerPC64 ELF together. A standalone ISO is insufficient. No commercial games, firmware or keys are bundled.

## Reported compatibility

The reference project reports these results on a Zenfone Max Pro M1 (Snapdragon 636, Adreno 509, ARM64 Android) and x86_64 Linux host harness:

| Title | Verified Status | Notes & Current Limits |
|---|---|---|
| **Grand Theft Auto: San Andreas** (`BLES02219`) | Boots from local ISO + ELF through Rockstar intro logos, EULA (`Press X to Continue`), Main Menu, New Game, and loading screens into **live 3D Los Santos gameplay** with HUD (`$0`, clock, fist icon, radar, subtitles). | ~3.5–5.5 FPS in 3D on Snapdragon 636. NV40 skinning needs visual validation; audio output is silent. |
| **Ping Pong · Cell Lab Frame** | Full bot match (0–11) and menu loop. | ~45–60 FPS in sampled intervals; direct framebuffer output. |
| **Basicwater · Cell Lab Flight** | 720p Open Sea flight scene, aircraft + instruments, touch throttle (0% → 10%). | ~3 FPS in chase view; software rasterization, no sound. |

No game ISOs, ELFs, firmware, or keys are included in this repository. Supply your own local backups or trusted homebrew builds.

## Quick Start: Build the Android APK

### Prerequisites (Linux)
- `python3`, `ffmpeg`, `zip`, `openssl`
- Cross-compilers & binutils: `aarch64-linux-gnu-gcc-13`, `aarch64-linux-gnu-as`, `aarch64-linux-gnu-ld`, `aarch64-linux-gnu-nm`, `powerpc64-linux-gnu-as`, `powerpc64-linux-gnu-ld`, `powerpc64-linux-gnu-gcc-13`
- JDK (with JNI headers and `javac`/`keytool`), `r8.jar` / `d8.jar`
- Android SDK Platform 33 (`android.jar`) and Build-Tools 34 (`aapt`, `zipalign`, `apksigner`)
- `adb` for installing and testing on an ARM64 Android device

### 1. Run Regression Tests

From the repository root:

```sh
python3 tools/verify.py
python3 dusk/external/launcher/tests/check.py
```

### 2. Build & Install the APK

From `dusk/external` with your toolchain and SDK paths exported:

```sh
export INC=/usr/include
export ANDROID_JAR="$ANDROID_HOME/platforms/android-33/android.jar"
export BT="$ANDROID_HOME/build-tools/34.0.0"
# Optional if the SDK's d8.jar is older:
# export R8_JAR=/path/to/r8.jar

cd dusk/external
sh launcher/build.sh
"$BT/apksigner" verify --verbose build/library/Cell-ARM-Lab.apk
adb install -r build/library/Cell-ARM-Lab.apk
adb shell am start -n org.cellarmlab.player/.Library
adb logcat -s CellPlayer:I
```

`launcher/build.sh` compiles `libcell.so` (ARM64 `-O3`), packages `Cell-ARM-Lab.apk`, and generates a local debug keystore under `dusk/external/build/library/` (ignored by Git).

## Architecture & Repository Layout

| Path | Role |
|---|---|
| [`dusk/ppe_cpu.h`](dusk/ppe_cpu.h) | PowerPC64 PPE + VMX/AltiVec interpreter |
| [`dusk/external/retail.h`](dusk/external/retail.h) | LV2 syscalls, multi-threaded PPU scheduler, `cellSysutil`, `cellSync2`, `cellAudio` HLE |
| [`dusk/external/gcm.h`](dusk/external/gcm.h) | RSX FIFO command processor, `cellGcmSys` HLE, 256 MiB VRAM, YUV420 & surface management |
| [`dusk/external/rsx_draw.h`](dusk/external/rsx_draw.h) | 2D/3D software RSX rasterizer (scanline x-clipping, Z-buffer, DXT1/3/5 block cache, Morton swizzle, blending) |
| [`dusk/external/launcher/disc.h`](dusk/external/launcher/disc.h) | Multi-extent ISO 9660 reader (`/dev_bdvd/`, 64 concurrent file handles) |
| [`dusk/external/launcher/native.h`](dusk/external/launcher/native.h) | JNI bridge, `ANativeWindow` 720p presentation, adaptive boot frame-skipping |
| [`dusk/external/launcher/Player.java`](dusk/external/launcher/Player.java) & [`Library.java`](dusk/external/launcher/Library.java) | Android game library UI, ISO/ELF importer, virtual touch & gamepad input |
| [`tools/verify.py`](tools/verify.py) | Offline verification suite (CPU, SPU, ELF, Orbit/Tide graphics, audio, timing regressions) |
| [`experiments/`](experiments/) & [`dusk/`](dusk/) | Earlier standalone SPU/PPE translation and Vulkan/GLES prototypes retained for regression baselines |

## Contributing

1. Branch from the current integration commit and keep external ISOs, ELFs, guest-embedded APKs, and signing keys (`signing.jks`, `signing.pass`) out of Git.
2. Run `python3 tools/verify.py` and `python3 dusk/external/launcher/tests/check.py` after any runtime or launcher change.
3. Verify on an ARM64 Android device with `adb logcat -s CellPlayer:I` when modifying PPU, RSX, or launcher code.
