# Dusk • Integrated ARM experiments 7–12

Dusk is the translated fixture baseline. For live guest execution follow the external runner. Use this directory for PPE decoding, SPU translation and shared CPU tests.

[Developer guide](../DEVELOPMENT.md) · [Current project status](../README.md)

This is an original bare-metal test application for a narrow experimental ABI. The big-endian PowerPC64 and SPU programs have been translated ahead of time to AArch64 and executed on a physical ASUS_X00TD running Android 9. Only the laptop-side build, packet checks, statistics and video encoding used the workstation. There is no retail game content. The guest is not packaged to run on stock PS3 firmware. Neither guest binary was verified against physical Cell hardware.

## What runs

7. scene.s is assembled as an ELF64 PowerPC application. ppe.py decodes its instruction words and emits C with direct branches, 64-bit integer registers, big-endian loads/stores, a count register and a comparison flag. The application selects motion data and writes vertex packets. A companion interpreter runs the same application during verification. This single-program decoder supports only the encodings used here. The interpreter now maps validated loadable segments and starts at the ELF entry point. See the [loader regression tests](tests/README.md).
8. layer.s is an ELF32 SPU program. translate.py lowers its control flow to ARM via GCC. Each of six instances has 128 vector registers and a 256 KiB local store. Each receives a 16 KiB mesh, adds a displacement to 504 positions, and returns the updated mesh. FA uses ordinary host floating-point semantics on finite inputs. The extra add/rotate/XOR workload generates a scratch result. It is synthetic stress, independent of the displayed geometry.
9. Two private sc services launch/wait for the six jobs and submit the FIFO. Shared memory, host barriers and [queued DMA and mailboxes](SERVICES.md) model a small subset of platform behavior. No LV2, PPU threading, actual RSX memory mapping, asynchronous DMA timing, encrypted SELF loading or SPURS services.
10. Four RSX method families are decoded in the packet format used here. Clear color and color clear, begin/end triangles, and immediate float vertex attributes 3 and 0 are converted to a Vulkan render pass, a mapped vertex buffer and a draw. Method offsets were cross-checked against https://github.com/RPCS3/rpcs3/blob/master/rpcs3/Emu/RSX/gcm_enums.h . The shaders are fixed GLSL pass-through shaders. No RSX shader translation, arbitrary state, textures or depth buffer. The draw submits 1,008 triangles including degenerate padding.
11. world.py prepares original static meshes and motion tables. The guest controls the frame using a phase passed to it. The phone renders to an offscreen Vulkan image. The movie contains 120 device-rendered captures encoded at 30 fps, with no timing claim. No screen presentation, input or audio is implemented.
12. One device establishes a feasibility point only. No FPS for commercial games or minimum chipset follows from this example.

## Verification and measurement

The first run uses scaling/first.c. For three phases the native and interpreted PPE paths produce identical full main memory. Each SPU's state is compared to the SPU interpreter. analyse.py independently reconstructs the FIFO, checks all vertex payloads and samples interior pixels via barycentric interpolation with tolerance 2 out of 255. It reports outliers. Capture and verification are outside the timed series. summary.csv uses the first five frames of each short run as warmup. Group 8 includes all timed frames in a 30-second wall-clock loop. Times cover the PPE, dispatch, all six SPUs, command generation, translation, Vulkan submission and queue idle. They exclude telemetry output, program compilation, startup and capture. The attachment is allocated at 1920x1080. Smaller tests change render area, viewport and scissor.

## Reproduction and data

The second version test.c captures a full cycle and checks PPE memory and SPU state against the interpreters for all 120 phases. scaling.csv contains interleaved traces at 720p. workers.csv discards the first two samples per condition and reports 32 measurements per cell. The one-worker mode runs six jobs sequentially on the coordinator. The other modes distribute them cyclically across 2, 3 or 6 active threads. All pool threads still join barriers, including idle ones. Android controls scheduling, clocks and core selection. Worker counts are software choices, not hardware core requirements. A stale binary ran the second test again before the sustained variant. repeat.csv and repeat-timing.bin contain that second set of measurements. All raw capture frames from the repeat matched scaling.bin byte for byte. To avoid duplication only the first copy of the frames is included, compressed in scaling.bin.xz.

sustained/heavy.c checks consistency across worker counts, then cycles through blocks of 12 frames each on two, three and six workers with rotating order, 512 rounds per vertex at 720p. heavy-summary.csv includes all samples. The 33.333 ms threshold is a comparison point only. The completion of an offscreen frame is not display presentation. Median component times need not sum. The time for CPU command submission, GPU execution and waiting is combined.

Run python3 analyse.py, python3 scaling_analysis.py and python3 heavy_analysis.py on extracted data with FFmpeg available. These write summaries, stills and movie. The traces retain all frame times. All tests are for these trusted fixtures only.

Use a separate working copy to rebuild. The ELF files are included. To regenerate use sh assemble.sh with Python 3, binutils-powerpc64-linux-gnu and GNU Binutils 2.42 configured for spu (set AS_SPU, LD_SPU, DUMP_SPU paths). Then use the AArch64 GCC 13 cross toolchain, glslangValidator, spirv-val and Vulkan headers (HEADERS pointing at the parent of vulkan/ and vk_video/).
- First variant: save test.c elsewhere, copy scaling/first.c to test.c, run sh build.sh then python3 run.py DEVICE_SERIAL.
- Scheduling variant: restore test.c or generate it with python3 scale.py. Run sh build.sh then python3 runscale.py DEVICE_SERIAL.
- Heavy variant: run sh heavy.sh then python3 runheavy.py DEVICE_SERIAL.

Check successful build before deployment. ADB requires one authorized ASUS_X00TD. The scripts transfer only armdemo to a random temporary path and remove it in a finally block. No game data, firmware or root access is needed.
