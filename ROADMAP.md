# Roadmap

The baseline regression tag is `experiments-01-12`. Keep `python3 tools/verify.py` and `python3 dusk/external/launcher/tests/check.py` passing as the emulator evolves.

## Reference milestones through 100b842

1. **Separate loader & differential CPU suites** ([`dusk/tests/`](dusk/tests/README.md)): ELF mapping, malformed input checks, and 256 PPE / 256 SPU differential tests.
2. **Guest services & multi-threaded LV2 scheduler** ([`dusk/external/retail.h`](dusk/external/retail.h)): Cooperative/preemptive PPU threads, mutexes, condvars, semaphores, event queues, `cellSysutil`, `cellSync2`, and `cellAudio` notification queues.
3. **Standalone Android APK launcher** ([`dusk/external/launcher/`](dusk/external/launcher/README.md)): Self-contained APK build (`libcell.so` + Java UI) with SAF ISO/ELF import, virtual controls, and gamepad support.
4. **Multi-extent ISO 9660 & 256 MiB RSX VRAM** ([`disc.h`](dusk/external/launcher/disc.h), [`gcm.h`](dusk/external/gcm.h)): Supports large multi-extent assets (such as `PS3DATAMAIN.OBB`) and 256 MiB RSX memory.
5. **RSX 2D/3D software rasterizer** ([`rsx_draw.h`](dusk/external/rsx_draw.h)): Scanline x-clipped triangles, Z-buffer, near-plane clipping, DXT1/3/5 block cache, Morton swizzle, vertex color modulation, and blending.
6. **Live 3D retail gameplay (GTA: San Andreas `BLES02219`)**: Boots from intro logos and EULA through menus and loading into live 3D Los Santos gameplay with HUD on ARM64 Android.

## 0.6.4 milestone

Vulkan compute now converts the completed framebuffer. CPU triangle shading uses perspective-correct UVs and smooth color. Next, compare a batch of GPU triangles against CPU output for coverage, depth, texture sampling and blending before moving whole draws. Keep guest reads synchronized with GPU writes.

## 0.6.8 milestone

Conditional vertex writes and separate address registers restored visible character meshes in the opening airport scene. Two overlapping flat triangles passed coverage and depth checks on Adreno 509. Next compare textured batches against CPU output before routing live draws through the GPU. Validate bone animation across more poses and inspect missing materials and lighting.

## 0.6.10 milestone

A live DXT1 game draw reached Adreno 509 through Vulkan. The shader covers a subset of opaque 720p batches. Cache transformed vertices and DXT blocks within each draw only. The next performance experiment should keep color and depth on the GPU across compatible draws, with synchronization at guest reads or CPU fallback. Compare the same scene and camera before attributing speed changes to any one optimization.

## 0.7.1 status and next work

1. Use CellPerf and tools/frame_report.py to separate interpreter, graphics and presentation costs over the same gameplay interval. Distinguish loading screens from player-controlled movement.
2. Expand ARM64 coverage with guarded memory operations and control flow. Differential-test register aliasing, faults, branch targets and instruction budgets. Revisit VMX multiply-add only after resolving the vector mismatch.
3. Continue using validated hot offsets across launches. Compare compilation and execution times before adopting a persistent native code format.
4. Reduce GPU readbacks. Compatible draws can reuse mapped inputs, but each GPU batch still writes through to CPU memory and waits for completion.
5. Diagnose the map stall with startup skipping disabled. Measure frame times and audio ring activity before attempting audio synchronization.
6. Trace the remaining stretched officer geometry, bright sky and vehicle materials. Compare identical poses across CPU and Vulkan paths.

## 0.8.0 work in progress

The branch `v0.8.0-gles-jit` replaces the per-instruction JIT entry with a
multi-block recompiler that also covers guest loads and stores, CR writes,
relative and indirect branches, single-precision FP and a wider VMX subset.
`jit_can_translate()` records the opcode words it rejects (`CellPerf`
`Miss0..3`) so coverage work can follow the guest instead of guessing.

Draws are no longer rasterized on the CPU. `launcher/gpu_gles.c` translates
NV40 vertex programs into GLSL ES, caches 16 FBOs keyed by VRAM offset with a
CPU-hash check, decodes DXT1/3/5 to RGBA on upload, and drives two texture
units plus fragment-program alpha test, blend, depth and colour mask. EGL and
GLESv2 replace Vulkan for both drawing and presentation. The software
rasterizer is retained but unreachable under `LIBRARY_APP`; a runtime switch
to select it is still missing, so there is currently no CPU oracle for a
given frame.

Not yet validated. The next step is a fixed-scene measurement of JIT coverage,
CPU/RSX split, rejected opcodes and unsupported system calls, then a decision
on SPU/SPURS emulation, which the runtime still does not implement.

See the [developer guide](DEVELOPMENT.md) for build and validation commands.
