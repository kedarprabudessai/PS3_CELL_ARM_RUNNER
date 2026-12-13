# Experiment 19 · ARM startup diagnostics

The external runner now accepts a constrained subset of version 2 PowerPC SELF containers with plain or zlib-compressed, unencrypted load segments. It verifies segment bounds and passes the reconstructed image to the existing ELF loader. An encryption flag on a populated load segment stops the run before mapping. The test path does not verify signatures, decode protected payloads, install firmware or link PRX imports. Use only trusted, separately built test programs.

## Reproduce on Android

Build as in [Experiment 18](README.md), then run from this directory with SERIAL set to the device.

```sh
sh build.sh
python3 startup.py "$SERIAL"
python3 probes.py "$SERIAL"
python3 run.py "$SERIAL" compare
```

The optional second argument to startup.py is a local protected SELF file under 32 MiB. It is temporarily copied to a private shell directory on the device. Inspection mode never dispatches guest instructions, and the test expects a protected segment diagnostic. The script removes its remote files on exit. Keep personal game files outside the project.

The PUP option in inspect_disc.py now counts update package entries and flash packages using bounded tar reads and header checksums. This does not authenticate firmware. The [SELF segment layout](https://github.com/RPCS3/rpcs3/blob/master/rpcs3/Crypto/unself.h), [LV2 service numbers](https://github.com/RPCS3/rpcs3/blob/master/rpcs3/Emu/Cell/lv2/lv2.cpp) and [page flags](https://github.com/RPCS3/rpcs3/blob/master/rpcs3/Emu/Cell/lv2/sys_memory.h) informed these fixtures.

## Zenfone results

- Plain and compressed fixtures with both direct and descriptor entry printed ARM PASS. Invalid metadata offsets, out-of-range storage, protected content and truncation were rejected. These generated fixtures test the segment parser and contain no commercial software.
- Calls 348, 349 and 352 exercise simplified allocation, free and capacity queries in the 64 MiB flat guest buffer. The probe verified 64 KiB and 1 MiB requests, alignment, capacity changes and release. Invalid flags and double free stopped execution. The model does not enforce page permissions or return all LV2 error codes.
- The interpreter caches the current executable segment bounds for instruction fetch. Fault reports include the PC and instruction word when available. The prior loader, byte-vector, channel and CPU regressions passed on ARM.
- The 960-frame offscreen comparison matched all earlier command fingerprints and sampled images. The one-worker median was 3.871 ms with p95 5.464 ms on the Tide fixture. The earlier median was 5.738 ms under different run conditions. These measurements are not a controlled speedup estimate or retail game performance. Archived startup.csv is verified by the repository replay suite. Stress results remain from Experiment 18.

The next compatibility target is independently compiled homebrew using real library imports and process initialization. A retail boot still requires a usable executable image, runtime libraries, memory mappings and substantially wider CPU and graphics support.
