# Cell ARM Lab for Android · 0.7.1

ARM64 Android PS3 runtime and launcher. Imports local PowerPC64 ELFs, unencrypted developer SELFs, or ISO 9660 disc images alongside a prepared ELF, runs them on the project's PowerPC64 PPE/VMX interpreter and 256 MiB RSX 2D/3D software rasterizer, and includes a built-in PowerPC self-test.

The gameplay report below comes from the reference project. See [integration checks](../../../DEVELOPMENT.md) for the scope of local testing.

## 0.7.1 execution and display

Install the signed update from the repository root with `adb install -r releases/Cell-ARM-Lab-0.7.1-arm64.apk`. The emulator stores a list of frequently used guest instruction addresses under the Android cache directory keyed by the guest identifier. Clearing this cache costs a warm start. It never requires root.

The JIT covers a small set of integer and VMX operations. The interpreter handles all other instructions. Startup still skips some draws until the 3D threshold because the full-presentation trial stalled at the map. After that point the player presents completed guest frames. Late frames run immediately. The app has a nonblocking stereo audio path, but the tested game has been silent.

Follow [execution validation](../../../DEVELOPMENT.md#071-arm64-execution-and-profiling) for the device test and counters. From the repository root, convert a single guest process log with `python3 tools/frame_report.py game.log > frames.csv`.

## 0.6.10 hybrid rendering

Eligible opaque 3D draws now use a tiled Vulkan compute shader for perspective-correct UVs, texture sampling, vertex modulation, alpha tests and depth. The CPU handles projection and clipping and renders unsupported batches. The 4,096-entry vertex cache and 1,024-block DXT cache expire between draws. This version does not enable the optional 0.6.8 skinning trace.

See [device tests](../../../DEVELOPMENT.md#textured-vulkan-validation) for limits and verification. To update in place use `adb install -r releases/Cell-ARM-Lab-0.6.10-arm64.apk` from the repository root with a matching signing certificate.

## 0.6.8 character rendering

The signed APK includes one-vertex diagnostics. See [renderer validation](../../../DEVELOPMENT.md#068-rsx-validation) for build flags and tests. On the Zenfone, San Andreas reached the airport with visible animated characters and readable subtitles. Game triangles are still processed on the CPU. The Adreno triangle experiment runs as a separate executable.

## 0.6.4 Vulkan output

Device check on Zenfone Max Pro M1, BLES02219: New Game reached the opening police scene with a visible HUD and vehicle. Large stretched triangles and corrupt subtitles persist. Inspect vertex positions and skinning before attributing these defects to framebuffer conversion.

Install Vulkan development headers and glslangValidator on the build host. Set `VK_INC` to the directory containing `vulkan/vulkan_core.h` if it is outside /usr/include. The build compiles [scanout.comp](scanout.comp) to embedded SPIR-V. The Android system supplies libvulkan.so.

Run `adb logcat -s CellGPU:I CellPlayer:I` during launch. Expect the device name, pixel self-test and first converted frame. [scanout.c](scanout.c) allocates one coherent buffer for the guest process. It waits for compute completion and copies rows to the Android window respecting stride. A failed initialization, pixel comparison or dispatch selects CPU conversion for that process. This round trip can cost more than CPU conversion alone.

## 0.6.3 device checks

San Andreas BLES02219 reached the opening airport sequence and the street with the bicycle marker on a Zenfone Max Pro M1. This clears the previous stop at PC 0xFA300. Character meshes are missing or severely distorted, textures and text are corrupted and output is silent. Do not use the 0.6.1 frame rate as a baseline. The new counter excludes interpreter slices without a posted frame.

For paired disc games, touch the left portion of the screen like a stick centered at 22.5% width and 50% height. Release to center. Tap upper center for Start, middle right for Cross, upper right for Circle, lower center for Square or lower right for Triangle. Android Back pauses.

Run `python3 launcher/tests/vertex.py` to check vector and scalar register routing. Run `python3 launcher/tests/stvebx.py` after building the runner. Copy build/stvebx.elf and build/runner-high into an Android test directory. Run `./runner-high <stvebx.elf` there and expect STVEBX PASS. This uses all 16 byte lanes, zero-base addressing and adjacent byte guards.

## Retail & ISO Support

Select one local ISO and its separately prepared big-endian PowerPC64 ELF together in **Import game**. The picker pairs them automatically, copies the ELF into private app storage, and keeps a read grant for the local ISO (keep the original ISO in place).

- **Multi-extent ISO 9660 (`/dev_bdvd/`)**: [`disc.h`](disc.h) supports multi-extent files (e.g. `PS3DATAMAIN.OBB`) with up to 8 extents per file and 64 concurrent file handles.
- **Grand Theft Auto: San Andreas (`BLES02219`)**: Boots on ARM64 Android (Zenfone Max Pro M1, Snapdragon 636) through `PARAM.SFO` inspection, `cellGame`, `sys_fs`, `cellSync2`, `cellAudio` notification queues, LV2 semaphores, `sys_ppu_thread_create`/`join`, controller polling, RSX YUV420 video playback, EULA (`Press X to Continue`), Main Menu, New Game, loading screens, and live 3D Los Santos gameplay with HUD (historical reference measurement, ~3.5–5.5 FPS in 3D). NV40 skinning needs visual validation and audio output is silent.

## Play

1. Open **Cell ARM Lab** and choose **Run PowerPC self-test** (expect `ARM PASS`).
2. Choose **Import game** and select an ELF/SELF/ZIP, or an ISO paired with its ELF.
3. Tap **Play** / **Test**. Tap the right half of the screen for Cross (`X`), upper-right for Circle (`O`), left side for D-Pad Up/Down, or connect a gamepad. Press Android Back to pause, check frame timings, or return to the library.

| Input | What the importer reads |
|---|---|
| ELF, SELF or EBOOT.BIN | Big-endian PowerPC64 ELF or unencrypted developer SELF, smaller than 32 MiB |
| Local ISO 9660 | Copies `PS3_GAME/USRDIR/EBOOT.BIN` and keeps read access to the selected local ISO (2048-byte sectors, multi-extent files) |
| ZIP | First matching executable or ISO (256 MiB nested seek limit; select large ISOs directly) |

## Build and Verify

Use the [Linux prerequisites](../../../DEVELOPMENT.md#2-build-from-a-clean-checkout), OpenSSL, a JDK with JNI headers, Android SDK Platform 33, and Build-Tools 34 (`R8_JAR` optional if the SDK's `d8.jar` is older). Run from `dusk/external`:

```sh
export INC=/usr/include
export ANDROID_JAR="$ANDROID_HOME/platforms/android-33/android.jar"
export BT="$ANDROID_HOME/build-tools/34.0.0"

python3 launcher/tests/check.py
sh launcher/build.sh
"$BT/apksigner" verify --verbose build/library/Cell-ARM-Lab.apk
adb install -r build/library/Cell-ARM-Lab.apk
adb shell am start -n org.cellarmlab.player/.Library
adb logcat -s CellPlayer:I
```

`launcher/build.sh` generates a local signing key and password under the ignored `build/library/` on first run. Keep `signing.jks` and `signing.pass` private and out of Git; updating an existing install requires the same signing key.

## Code Map

- [`GuestFile.java`](GuestFile.java) & [`Library.java`](Library.java): File validation, ISO/ELF pairing, and library management.
- [`Player.java`](Player.java): Frame loop (`CellPlayer` thread), touch & gamepad mapping, lifecycle handling.
- [`native.h`](native.h): JNI entry points (`attach`, `step`), `ANativeWindow` 720p blit, adaptive boot frame-skipping.
- [`disc.h`](disc.h): Multi-extent ISO 9660 directory/file reader and LV2 `sys_fs` handle table.
- [`../gcm.h`](../gcm.h) & [`../rsx_draw.h`](../rsx_draw.h): RSX FIFO decoder, 256 MiB VRAM, and 2D/3D software rasterizer.
- [`../retail.h`](../retail.h) & [`../../ppe_cpu.h`](../../ppe_cpu.h): LV2/PPU thread scheduler, HLE imports, and PowerPC64 PPE/VMX interpreter.
