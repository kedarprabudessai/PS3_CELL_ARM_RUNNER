# Cell ARM Lab

An experimental Cell-to-ARM64 runtime for Android. The original demo, **Dusk**, translates a big-endian PowerPC64 program and six SPU jobs ahead of time. A small RSX command decoder sends triangles to Vulkan on a Zenfone Max Pro M1 (Snapdragon 636, Adreno 509).

[![Dusk rendered on the Zenfone](media/Dusk.png)](media/Dusk-Zenfone.mp4)

[Watch the 120-frame capture](media/Dusk-Zenfone.mp4) · [Architecture and reproduction](dusk/README.md) · [Next milestones](ROADMAP.md)

[Experiment 16 · Orbit](dusk/orbit/README.md) adds a standalone ARM64 OpenGL ES scene with shader and presentation checks.

[Experiment 17 · Tide](dusk/tide/README.md) connects an original PowerPC guest and six translated SPU jobs to the Orbit renderer, input and PCM audio.

[Experiment 18](dusk/external/README.md) loads external PowerPC test executables on ARM64 and adds local disc metadata checks.

[Experiment 19](dusk/external/STARTUP.md) tests unencrypted SELF loading, startup diagnostics and guest page allocation on Android.

[Experiment 20 · Relay](dusk/external/relay/README.md) resolves six guest imports, tests thread startup and compares cached ARM code with the interpreter.

## Playable homebrew on Android

[Cell Lab Frame](dusk/external/STARTUP.md#continuous-ping-pong-on-android) ran a complete Ping Pong bot match on a Zenfone Max Pro M1. The guest drew 720p pixels directly into two video buffers. Android presented the frames and forwarded touch input to one virtual controller. The match reached 0–11 and returned to the menu.

The [build instructions](dusk/external/STARTUP.md#ping-pong-first-frame-supersedes-the-initial-graphics-stop-above) require a separately supplied, trusted developer SELF. The generated APK embeds that executable and stays local. This test exercises direct framebuffer output. General RSX rendering and commercial game compatibility remain open.

## Start here

Use Python 3 and FFmpeg on Linux to replay the archived checks. This does not connect to a device or run a host CPU benchmark.

```sh
python3 tools/verify.py
```

The [integrated demo](dusk/) is the starting point for new emulator development. The numbered directories under [experiments](experiments/) preserve the earlier prototypes, including historical x86 measurements. Active work targets ARM64.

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
