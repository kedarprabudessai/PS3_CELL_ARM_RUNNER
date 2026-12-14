# Cell ARM Lab

[0.4.0 ARM64 development APK](releases/Cell-ARM-Lab-0.4.0-arm64.apk) · [Latest startup result and reproduction](dusk/external/launcher/README.md)

San Andreas reached disc metadata and graphics initialization in the ARM64 diagnostic runner. Gameplay remains unsupported.

Cell ARM Lab is an experimental PS3 runtime for ARM64 Android. It interprets PowerPC64 homebrew executables and implements selected system and graphics services. Earlier experiments translate known PPE and SPU fixtures ahead of time.

**[Developer setup and handoff](DEVELOPMENT.md)** · [Device tests](dusk/external/STARTUP.md) · [Roadmap](ROADMAP.md)

**[Android player and build instructions](dusk/external/launcher/README.md)** · Import trusted homebrew, launch either tested game and run a built-in PowerPC self-test from one APK. Retail games remain unsupported.

## What runs today

Tested on a Zenfone Max Pro M1 with a Snapdragon 636 and Adreno 509.

| Guest | Verified result | Current limits |
|---|---|---|
| [Basicwater · Cell Lab Flight](dusk/external/STARTUP.md#basicwater-on-android) | Open Sea loaded, the aircraft and instruments rendered at 720p, and touch increased throttle from 0% to 10%. About 3 FPS in chase view. | Software rasterization, approximate scenery and lighting, no sound. A complete flight remains unverified. |
| [Ping Pong · Cell Lab Frame](dusk/external/STARTUP.md#continuous-ping-pong-on-android) | A full bot match reached 0–11 and returned to the menu. The optimized match ran around 45–60 FPS in sampled intervals. | Direct framebuffer output and one virtual controller. |
| [Retail startup diagnostic](dusk/external/STARTUP.md#retail-startup-on-arm64) | A locally supplied GTA V executable reached a network module load request. | No commercial game frame or gameplay. |

The games exercise different rendering paths. Their frame rates cannot predict performance on other titles. The repository contains no third-party game executables. Supply trusted developer builds locally using the [launch guide](DEVELOPMENT.md#4-launch-a-trusted-guest).

## First check

From the repository root on Linux, install Python 3 and FFmpeg and run

```sh
python3 tools/verify.py
```

This replays archived checks without a phone. For live development, start in [dusk/external](dusk/external/README.md). The [developer guide](DEVELOPMENT.md) covers toolchains, building, Android installation, debugging and regression checks.

## Earlier experiments

The original Dusk demo translates a big-endian PowerPC64 program and six SPU jobs ahead of time and sends triangles to Vulkan. The image below shows Dusk.

[![Dusk rendered on the Zenfone](media/Dusk.png)](media/Dusk-Zenfone.mp4)

[Watch the 120-frame capture](media/Dusk-Zenfone.mp4) · [Architecture and reproduction](dusk/README.md) · [Next milestones](ROADMAP.md)

[Experiment 16 · Orbit](dusk/orbit/README.md) adds a standalone ARM64 OpenGL ES scene with shader and presentation checks.

[Experiment 17 · Tide](dusk/tide/README.md) connects an original PowerPC guest and six translated SPU jobs to the Orbit renderer, input and PCM audio.

[Experiment 18](dusk/external/README.md) loads external PowerPC test executables on ARM64 and adds local disc metadata checks.

[Experiment 19](dusk/external/STARTUP.md) tests unencrypted SELF loading, startup diagnostics and guest page allocation on Android.

[Experiment 20 · Relay](dusk/external/relay/README.md) resolves six guest imports, tests thread startup and compares cached ARM code with the interpreter.

| Stage | Working code |
|---|---|
| [1](experiments/01-shuffle/) | Byte shuffle translation and NEON checks |
| [2](experiments/02-workers/) | Six-worker vector and memory tests |
| [3](experiments/03-compute/) and [4](experiments/04-memory/) | Vulkan compute, scheduling and transfer comparisons |
| [5](experiments/05-runtime/) | SPU ELF loader, interpreter and modeled DMA |
| [6](experiments/06-recompiler/) | Block translation and six communicating instances |
| [7–12](dusk/) | PowerPC translation, six SPUs, command decoding, rendering and timings |

## What the measurements mean

In the [sustained 720p test](dusk/heavy-summary.csv), two, three and six active CPU workers each finished 683 of 684 offscreen frames within 33.33 ms. This measures a single original scene with synthetic arithmetic. The runtime uses private system calls, simulated transfers and fixed shaders. Commercial software compatibility and minimum hardware remain unknown.

No game images, firmware, keys or third-party game assets are included. Use only trusted test executables. Keep hardware runs in a separate working copy because the original scripts overwrite their local traces.

## Continue development

Branch from main for each change, keep the baseline traces intact, and add a small regression fixture alongside any new translated operation. Record the device, toolchain, workload and validation method for new measurements. Link the results from this page when the change lands.

## ARM development checkpoints

- [PowerPC loader and instruction tests](dusk/tests/README.md) cover ELF mapping, boundary accesses and differential checks against independent scalar results.
- [Guest services](dusk/SERVICES.md) describes the demo ABI, DMA queue and resumable channel operations.
- The measurements under Dusk are the original baseline. Use a scratch checkout for new hardware captures.
