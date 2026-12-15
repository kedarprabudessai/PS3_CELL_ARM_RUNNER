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

## Next Development Tasks

1. **Skeletal / Vertex Program (`vp_prog`) Skinning**: Validate the partial NV40 vertex program interpreter and bone-matrix skinning in [`rsx_draw.h`](dusk/external/rsx_draw.h) so animated character meshes render without rigid-transform distortion.
2. **Hardware OpenGL ES / Vulkan RSX Backend**: Offload 3D triangle rasterization and DXT texture sampling from CPU to Adreno/Mali GPUs to reach 30+ FPS.
3. **PowerPC64 → ARM64 JIT Recompiler**: Compile hot PPU blocks to native AArch64 machine code (extending [`dusk/external/relay/`](dusk/external/relay/README.md)) to remove interpreter bottlenecks.
4. **Audio Output (`cellAudio` → Android AudioTrack / AAudio)**: Mix `cellAudio` port buffers into real-time Android PCM playback.

See the [Developer Guide](DEVELOPMENT.md) for source entry points, build prerequisites, and validation commands.
