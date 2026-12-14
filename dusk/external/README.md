# Experiment 18 · External guest execution

Use the [Android library app](launcher/README.md) to import trusted homebrew from the system picker and switch games without rebuilding.

The active Android runner supports direct framebuffer Ping Pong and a limited indexed-triangle renderer for Basicwater. Start with the developer guide to build either app. The original experiment below covers the standard CLI and Tide benchmarks.

[Developer guide](../../DEVELOPMENT.md) · [Current project status](../../README.md)

The ARM64 runner is linked before its PowerPC fixtures. It reads a big-endian ELF64 from stdin and interprets it. The renderer uses the existing translated SPU layer kernel. This is an offscreen diagnostic build. Only run trusted developer fixtures.

- The separately assembled hello program uses no Dusk graphics ABI. The direct entry and 32-bit code/TOC descriptor forms both printed ARM PASS on the Zenfone. It tests link-register calls, integer arithmetic, equality branches and simplified LV2-style process ID, timebase frequency and TTY write. The PID is synthetic and the timebase model returns 80 MHz. See [call numbers](https://github.com/RPCS3/rpcs3/blob/master/rpcs3/Emu/Cell/lv2/lv2.cpp) and [timebase](https://github.com/RPCS3/rpcs3/blob/master/rpcs3/Emu/Cell/lv2/sys_time.cpp).
- Bad descriptors, a truncated image, unknown instruction, runaway branch, unknown call and oversized TTY request failed closed. The standard interpreter budget is 100,000 instructions per call. A mapped high-address guest gets up to 100 million per dispatch. The current interpreter models multiple condition fields and SUBFIC carry.
- The SPU interpreter and translator passed all 65,536 ordered byte pairs for ABSDB and AVGB against independent equations. The earlier 512 CPU cases, 64 DMA workloads and embedded Tide capture passed again.
- Tide still relies on two private services. A host worker pool schedules six independent jobs and joins before guest FIFO generation. Each worker owns separate SPU state and DMA regions. All 960 comparison frames matched the earlier command stream fingerprints. Eight images per configuration matched Experiment 17. The paced test checks one frame in 30 against both reference hashes.

The standard external build accepts files smaller than 32 MiB and has 64 MiB of flat guest memory. A generated 28,578,592-byte ELF with a descriptor in the second segment and a memory extent above 32 MiB loaded and returned from a single BLR. This checks layout and entry handling only.

## Device measurements

The paced run processed 4,800 frames in 83.45 seconds. The battery sensor reported 26 °C for all nine readings. This does not measure SoC temperature or establish thermal stability. Times cover guest execution through glFinish at 960 × 540, excluding sleep and readback. Each row covers 1,200 frames. Worker order rotates between groups.

| Workers | Median ms | p95 ms | Above 16.67 ms |
|---:|---:|---:|---:|
| 1 | 12.049 | 13.761 | 14 |
| 2 | 12.498 | 17.029 | 77 |
| 3 | 12.385 | 15.586 | 33 |
| 6 | 12.658 | 17.006 | 76 |

Prefer one worker for this light scene. These timings cannot predict retail game frame rates.

## Reproduce

Run python3 tools/verify.py at the repository root to check archived traces. Fresh Android tests use the Tide toolchain and a connected phone. Set INC to the EGL and GLES include directory, AS_SPU and LD_SPU to the SPU assembler and linker paths and SERIAL to the test device. From dusk/external run

```sh
sh build.sh
sh bytes.sh
python3 probes.py "$SERIAL"
python3 run.py "$SERIAL" compare stress
python3 check.py build
```

For a local ZIP containing one ISO or an ISO file, use `python3 inspect_disc.py "/path/game.zip" --pup "/path/PS3UPDAT.PUP" --deep`. Both flags are optional. The deep scan streams through the archive up to the boot header. The tool inspects ISO9660, SFO, executable and PUP metadata. It neither verifies a full archive checksum nor authenticates firmware. Keep retail files outside the repository. The runner does not execute SELF containers, install firmware or resolve PS3 libraries.
