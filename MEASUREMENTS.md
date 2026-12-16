# Device measurements

Numbers below are from the `v0.8.0-gles-jit` tree (versionName 0.8.0,
versionCode 19) installed on the reference device. They are posted frame
counters from `CellPerf`/`CellGPU` in the shipped player, not estimates.

## Device and workload

| | |
|---|---|
| Device | ASUS Zenfone Max Pro M1 (X00TD), Snapdragon 636, Adreno 509 |
| OS | Android 16, 6 visible cores, 2,674 MB RAM |
| Guest | GTA San Andreas BLES02219, disc image + prepared ELF on internal storage |
| Build | signed arm64 APK, `-O2`, JIT + GLES renderer |
| Scene | bicycle tutorial, after EULA and New Game, camera idle |

## Frame time

| Phase | 30 frames | Per frame | Notes |
|---|---|---|---|
| Library UI | – | – | native activity |
| Boot, logos, EULA | 29.8 s / 35.9 s | ~1.0 s | unchanged from 0.7.1; PPU bound |
| Loading into 3D | 0.5 s | 17 ms | mostly blank frames |
| First 3D frames | 3.1–5.9 s | 103–197 ms | shader and texture warm-up |
| Steady 3D | 4.06 s | **135 ms ≈ 7.4 FPS** | 5–9 FPS depending on scene |

Per-frame split in steady 3D (30-frame totals): PPU 2,028 ms, RSX 1,918 ms,
present 108 ms. So the frame is roughly 55% guest CPU and 45% GL work.

Guest throughput: 43.2 billion retired instructions over the run,
~50 M instructions per frame, ~440 M instructions/s. A 30 FPS target needs
~1.5 G instructions/s, which is above a single Cortex-A53 at 1.8 GHz.

## JIT coverage

`jit_ops / retired` is ~100% of executed instructions in steady state
(previously 2.57%). The `Miss*` counters now only carry the stub words:

| Word | Meaning | Count per ~5 s |
|---|---|---|
| `44000000` | `sc` (syscall) | 39,020 |
| `7c00040e` | `tw` / trap | 46 |
| `100003ca` | VMX (`vaddubm` class) | 30 |
| `1000038a` | VMX | 16 |

`sc` is deliberately not translated: every syscall bails out of the block,
runs one interpreted instruction, and re-enters the dispatcher (hash +
source `memcmp`). A hot polling loop therefore pays dispatcher cost per
iteration.

## What the guest calls

`CellPerf` reports the most frequent HLE entries per window:

| NID | Function | Count |
|---|---|---|
| `1573dc3f` | `sys_lwmutex_lock` | 9,027 |
| `1bc200f4` | `sys_lwmutex_unlock` | 9,027 |
| `8461e528` | `sys_time_get_system_time` | 4,228 |
| `8d`, `2b` | lv2 yield/sleep stubs | 3,719 |
| `21ac3697` | `cellGcmAddressToOffset` | ~1,000 |
| `4e2ee031` | `cellSync2` read | ~700 |
| `350d454e` | thread id | ~450 |

The game is contention-spinning on an lwmutex and polling wall-clock time
thousands of times per second. Those calls are also the `sc` bail sites.

## Renderer

Per 30 frames: 49,799 draws (1,660/frame), 48,237 VBO hits, 49,534 texture
hits, 38 shaders compiled for the whole session.

Per 5 s window, GPU-side wall time inside `gpu_gles_draw`:

| Stage | ms / 5 s | Share |
|---|---|---|
| `gl` draw + state submission | 805 | 17% |
| `tex` bind/upload | 515 | 12% |
| `vp` program + uniform sync | 524 | 10% |
| `vbo` | 114 | 3% |
| `ibo` | 71 | 2% |
| `fbo` | 31 | 1% |

Roughly 2.06 s of every 5 s is CPU-side GL submission: ~1,660 draws per
frame at ~40 µs each. Fill rate is not the limit; call count is.

## Memory

- Emulator process (`:guest`) RSS 441 MB with 96 MB of JIT code resident.
- Device reports 65 MB free / 202 MB available with the game running;
  lowmemorykiller evicted background apps before launch.
- `libcell.so` BSS is 903 MB (272 MB guest RAM, 256 MB VRAM, 32 MB file
  buffer, JIT tables).

## Known defects still visible

- Silent audio: `PCM=0`, the audio callback is never reached. There is no
  SPU/SPURS implementation in the runtime, so the game's job threads and
  audio submission never start.
- Large white regions: world geometry beyond the immediate street is not
  drawn (culling, missing draws or textures), though CJ, the bike, road,
  radar, HUD and the marker cone all render.
- A full JIT cache flush happens when the 96 MB code cache fills
  (~82k blocks). Counters drop to ~19k blocks and rebuild, producing
  ~550 ms frame spikes. `jit_invalid` stays 0, so this is capacity, not
  self-modifying-code invalidation.
