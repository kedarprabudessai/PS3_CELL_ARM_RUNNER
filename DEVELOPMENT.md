# Developer handoff

[Project overview](README.md) · [Roadmap](ROADMAP.md) · [Device results and guest hashes](dusk/external/STARTUP.md)

Start with the smallest test that exercises your change. The current Android runtime lives in `dusk/external`. The numbered experiments preserve earlier designs and measurements.

For the standalone Android app, follow the [library build and test guide](dusk/external/launcher/README.md). The separate guest-specific builds below remain useful for diagnostics.

## 0.6.4 renderer handoff

From `dusk/external`, run the following before changing the rasterizer.

```sh
python3 launcher/tests/check.py
python3 launcher/tests/half.py
python3 launcher/tests/vertex.py
python3 launcher/tests/raster.py
sh launcher/build.sh
```

The raster test runs the production C code with a triangle whose W values are 1, 2 and 4. At the first pixel, the expected texture coordinates are 2/11 and 1/11. Depth stays at 0.5. Color also interpolates during near-plane clipping. The 2D path retains affine coordinates.

The Vulkan test compares every pixel of a deterministic pattern on first use. On the Zenfone Max Pro M1, CellGPU identified Adreno 509 and reported a pass and guest conversion. A correct pixel transfer cannot establish that the guest vertices or textures are correct. Compare captures in the same scene and count posted frames before reporting speed changes.

## 0.6.1 checks

Use the [launcher build guide](dusk/external/launcher/README.md). Run `python3 dusk/external/launcher/tests/half.py` with a host C compiler and `python3 dusk/external/launcher/tests/check.py` with a JDK. These check binary16 conversions and importer behavior. The archived replay below does not exercise gameplay.

Build the high-address runner with `HOMEBREW_HIGH=1 sh build.sh` in dusk/external. On the device, run `./runner-high disc3 3<disc.iso <game.elf` with trusted matching local inputs. The Zenfone run reached flip 0 after 1,318,852 operations. The command-line probe stops there. Next, compare 0.6.0 and 0.6.1 on the same 3D scene, checking character joints, textures and frame times. The 0.6.1 APK signature matches the installed 0.6.0 build.

## 1. Replay the repository checks

From the repository root on Linux, with Python 3 and FFmpeg on PATH, run

```sh
python3 tools/verify.py
```

Use normal Python assertion mode. The script works in temporary directories and checks archived guest outputs, command streams, images and timings. Look for 120 distinct frames and the final pass message. This replay requires no phone, firmware or external game. It does not exercise the live homebrew renderer.

## 2. Build from a clean checkout

Use a Linux shell with Python 3, GNU binutils for PowerPC64 and AArch64, the AArch64 GCC 13 cross compiler, EGL/GLES development headers and Android platform tools. Relay also uses PowerPC64 GCC 13. Packaging requires aapt, zip, a JDK with keytool and jarsigner, and Android framework resources. The scripts call versioned compiler names directly.

```sh
# Run from the repository root. Adjust paths for your installation.
export INC=/usr/include
export FRAMEWORK=/usr/share/android-framework-res/framework-res.apk
for tool in python3 ffmpeg adb aarch64-linux-gnu-gcc-13 aarch64-linux-gnu-as \
  aarch64-linux-gnu-ld aarch64-linux-gnu-nm powerpc64-linux-gnu-as \
  powerpc64-linux-gnu-ld powerpc64-linux-gnu-gcc-13 aapt zip keytool jarsigner
do
  command -v "$tool" || echo "Missing $tool"
done
ls "$INC/EGL" "$INC/GLES3" "$FRAMEWORK"
cd dusk/external
sh build.sh
sh relay/build.sh
HOMEBREW_HIGH=1 sh build.sh
ls build/runner build/relay.elf build/runner-high
```

All commands below start in `dusk/external` unless specified. Keep the environment variables in the same shell. The ordinary runner uses 64 MiB of guest memory. The high-address runner supports the layout used by the two homebrew programs. Both builds share intermediate files, so run them sequentially.

## 3. Run on an ARM64 Android device

Enable USB debugging, connect the phone and authorize the workstation. The tested configuration was a Zenfone Max Pro M1, Snapdragon 636, Adreno 509 and Android 16. The scripts use ordinary ADB shell access.

```sh
adb devices -l
export SERIAL='replace-with-authorized-device-serial'
adb -s "$SERIAL" shell getprop ro.product.cpu.abi
python3 startup.py "$SERIAL"
python3 probes.py "$SERIAL"
python3 relay/test.py "$SERIAL"
(cd .. && sh tests/build.sh && python3 tests/device.py "$SERIAL")
```

Expect arm64-v8a. Some negative tests deliberately print interpreter stops. Check the script exit codes. The CPU suite checks 19 malformed images, 256 PPE cases, 256 SPU cases and 64 DMA/mailbox workloads. A failure here should be resolved before comparing frame rates.

## 4. Launch a trusted guest

Use the developer's [homebrew releases](https://github.com/utkuhalis/ps3-homebrew/releases). Compare the SELF hash with [the tested builds](dusk/external/STARTUP.md). Keep original filenames and store the files outside the repository. The guest loader is experimental and does not isolate untrusted inputs.

```sh
guest="$HOME/Downloads/basicwater.fake.self"
app=org.cellarmlab.flight
# For Ping Pong instead, set both variables as follows
# guest="$HOME/Downloads/pingpong.fake.self"
# app=org.cellarmlab.frame
sha256sum "$guest"
python3 retail_probe.py --homebrew "$SERIAL" "$guest"
sh frame.sh "$guest"
adb -s "$SERIAL" install -r build/frame/frame.apk
adb -s "$SERIAL" shell am start -W -n "$app/android.app.NativeActivity"
adb -s "$SERIAL" logcat -d -s CellFrame:I | tail -20
```

The probe stops at the first successful flip. The installed activity resumes the guest after each flip. The filename `basicwater.fake.self` selects Flight controls and package identity. Both builds write the same local APK path, so install one before building the other. Android retains both apps. Use the [flight controls](dusk/external/STARTUP.md#basicwater-on-android) or [Ping Pong controls](dusk/external/STARTUP.md#continuous-ping-pong-on-android).

The debug APK embeds the guest. Never commit or distribute it. Keep the local debug signing key if you intend to update an existing installation. A signature mismatch means the installed package was signed with a different key. Uninstalling it removes its app data.

## 5. Trace the execution path

| Work area | Entry points | What to inspect |
|---|---|---|
| Guest loading | [SELF](dusk/external/self_loader.h), [ELF](dusk/ppe_loader.h) | Segment bounds, entry descriptor, TOC and TLS |
| CPU | [Interpreter](dusk/ppe_cpu.h), [floating point](dusk/ppe_draw.h), [row copy](dusk/ppe_blit.h) | Fault PC and word, register state, condition bits and accurate resumption |
| System services | [Dispatch](dusk/external/engine.c), [imports](dusk/external/retail.h), [memory](dusk/external/memory_service.h) | Last syscall or library identifier, mapped ranges and output pointers |
| Display | [GCM](dusk/external/gcm.h), [Basicwater](dusk/external/flight.h) | FIFO headers, semaphore labels, index bounds, matrix and overlay passes |
| Android | [Activity](dusk/external/frame.h), [packaging](dusk/external/frame.sh) | Touch coordinates, flip index, lifecycle, elapsed milliseconds |

If the CLI reports a stop, record the last import, PC and instruction word before editing the decoder. If the CLI flips but Android stays black, inspect the active package and its CellFrame logs. If a game stalls after a flip, check saved registers, wait status and FIFO reset. A return value of 2 from the interpreter yields to the host and preserves the guest context.

## 6. Validate and share changes

- Start a topic branch from updated main. Keep original capture files intact. Use a scratch checkout for scripts that regenerate tracked output.
- For Ping Pong, build with `PAD_SMOKE_TEST=1 HOMEBREW_HIGH=1 sh build.sh` and run the homebrew probe. Check 2,600 flips and the nine published checksums. Rebuild without PAD_SMOKE_TEST before probing Flight.
- For Flight, verify initialization, at least 120 consecutive frames and a throttle change. Record the scene, device, build and frame intervals. Current logs report ten frames per interval after the initial sample. Divide 10,000 by elapsed milliseconds for FPS.
- Before opening a pull request, run the replay and relevant device tests, inspect `git diff --cached --stat` and run `git diff --cached --check`. Share summarized results and limitations. Exclude private paths, device IDs, logs, game data, firmware, APKs and signing material.

## 0.6.8 RSX validation

Run the following from `dusk/external` after the launcher build. The device fixture uses the same Vulkan setup and generated link stubs as the player.

```sh
for test in check half vertex raster ranges skinning texture; do
    python3 "launcher/tests/$test.py" || exit 1
done
sh launcher/tests/triangles.sh
adb push build/library/triangles /data/local/tmp/cell-triangles
adb shell chmod 755 /data/local/tmp/cell-triangles
adb shell /data/local/tmp/cell-triangles
adb logcat -d -s CellGPU:I CellDraw:I CellPlayer:I
```

The standalone Vulkan fixture draws two overlapping flat triangles in opposite winding order. It checks all 1280 × 719 pixels against an independent integer coverage and depth oracle. The input vertices occupy part of the remaining row of storage. On Adreno 509 there were zero mismatches. The fixture does not exercise texture mapping, guest shaders, blending or hardware triangle rasterization. The player still uses CPU triangles and Vulkan framebuffer conversion.

During a retail run, CellDraw records up to 32 distinct combinations of vertex layout and shader state. BLES02219 used attribute 7 formats 0x2c47 and 0x2847. These are four bytes per vertex, with strides of 44 and 40 bytes respectively. The skinning fixture exercises all four byte lanes through address register loads and indexed constant reads. Check the actual pose separately.

Register layout reference: [PSL1GHT NV40 definitions](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/rsx/nv40.h). Draw packets now join adjacent spans within one packet. Strip continuation across separate packets remains untested.

For the one-vertex diagnostic used in the signed 0.6.8 build, run `RSX_TRACE_SKIN=1 sh launcher/build.sh` and inspect `adb logcat -s CellSkin:I`. Omit the variable for a quiet build. The trace prints the arithmetic result even when the enabled mask is zero. Only enabled lanes commit.

The opening airport test read weights and indices correctly but executed both branches of a conditional sign selection. Independent condition lanes and address registers changed the sampled offset from −6 to +6. In the same draw the matrix lookup moved from constant 44 to 56. Keep the per-lane and dual-address fixtures in vertex.py and skinning.py passing. The decoding uses the public [NV40 instruction fields](https://github.com/ps3dev/PSL1GHT/blob/master/tools/cgcomp/include/nv40_vertprog.h).

Texture sampling uses format bit 13 for linear addressing, validates the byte span and resets the DXT cache per draw. Screen-space 2D atlases retain a linear compatibility path because applying the new layout universally scrambled menu glyphs. Check menu text, opening subtitles and 3D materials separately.

## Textured Vulkan validation

From `dusk/external`, build the launcher first to generate the shader and Android link stubs. Run these checks on an ARM64 Android device.

```sh
python3 launcher/tests/batch.py
python3 launcher/tests/texture.py
sh launcher/tests/textured.sh
adb push build/library/textured /data/local/tmp/cell-textured
adb shell chmod 755 /data/local/tmp/cell-textured
adb shell /data/local/tmp/cell-textured
adb logcat -d -s CellGPU:I CellDraw:I CellPlayer:I
```

The executable uses the actual Vulkan pipeline with deterministic inputs. It compares projected UVs, depth occlusion and ARGB or compressed texture colors against a scalar reference over 921,600 pixels per format. A separate DXT5 fixture checks an alpha selector split across two words. The host batch test covers tile ordering, overflow fallback and vertex cache invalidation. On Adreno 509 the four full-frame comparisons had zero mismatches and the alpha boundary test passed.

The player clips and projects vertices on the CPU. For eligible textured draws it bins screen triangles into 16×16 tiles and processes each pixel in guest submission order. Limits include 720p targets with 5120-byte pitch, opaque depth-writing lists or strips, less or less-equal comparison, and at most 256 triangles in a tile. Unsupported or small draws use CPU rendering. Thresholds in rsx_batch.h are heuristics. The first eligible upload uses a lower threshold for device verification. This backend copies color and depth both ways and waits for the queue after each dispatch. Inspect transfer and synchronization cost before lowering thresholds.

Use the guest PID when checking logs so standalone fixture submissions cannot be mistaken for in-game draws. CellGPU logs the first batch and every hundredth thereafter. CellDraw reports cache counts per roughly one million references and elapsed time for groups of 10,000 draws, including skipped calls. Frame counts refer to posted frames. A cache hit percentage does not measure the frame-rate improvement.
