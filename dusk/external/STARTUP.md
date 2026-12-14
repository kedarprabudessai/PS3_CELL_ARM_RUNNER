# ARM startup and Android homebrew

[Build and debug](../../DEVELOPMENT.md) · [Basicwater](#basicwater-on-android) · [Ping Pong](#continuous-ping-pong-on-android)

## Experiment 19 · ARM startup diagnostics

The external runner now accepts a constrained subset of version 2 PowerPC SELF containers with plain or zlib-compressed, unencrypted load segments. It verifies segment bounds and passes the reconstructed image to the existing ELF loader. The loader rejects protected segments and recognizes a limited developer SELF layout with raw data. The test path does not verify signatures, decode protected payloads, install firmware or provide a general PRX linker. Use only trusted, separately built test programs.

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

The later homebrew milestones below exercise selected imports and process initialization. A retail boot still requires a usable executable image, runtime libraries, memory mappings and substantially wider CPU and graphics support.

## Retail startup on ARM64

From dusk/external, run `sh build.sh` then `python3 retail_probe.py SERIAL /path/to/local.elf`.
Use a trusted, plain big-endian PPC64 ELF outside the repository. The script copies
the runner and executable into a private temporary directory on the selected phone
and removes both on exit. A disconnect can interrupt cleanup. No root is required.
Exit 1 indicates a stopped probe and 2 indicates loader rejection.

The local BLES01807 startup trace reached 3,372 interpreter operations, including
import trampoline instructions. The runner indexed 362 slots across 23 libraries,
initialized the main thread and TLS, and handled single-thread mutex operations.
It reported NET as unloaded, then stopped at cellSysmoduleLoadModule(0)
(NID 0x32267a31). The runner cannot load NET yet. No socket connection was attempted.
The trace tests executable startup only. It does not mount game assets, run a full
PS3 OS, or establish frame rate or playability.

Reference for [module IDs and status codes](https://github.com/RPCS3/rpcs3/blob/master/rpcs3/Emu/Cell/Modules/cellSysmodule.h).

## ARM64 homebrew memory and graphics handoff

Build with `HOMEBREW_HIGH=1 sh build.sh` in dusk/external. Run
`python3 retail_probe.py --homebrew SERIAL /path/to/pingpong.fake.self`
or supply basicwater.fake.self from the developer's releases. Use trusted files
only. Exit 1 is expected at these diagnostic stops. No PUP or package install is needed.

The single-process probe supports one 256 MiB reservation at 0x20000000,
one mapping per memory object, and first-fit search in 1 MiB units. Only mapped
blocks are accessible via the interpreter data path. Separate static storage
is demand-paged by Android. Release, aliases, protection flags, shared physical
accounting, blocking synchronization and general LV2 error semantics are incomplete.

- Ping Pong reached 3,502 operations. After 1 and 33 MiB mappings it requested
  _cellGcmInitBody with context output 0x10391438, 1 MiB command buffer and
  32 MiB I/O starting at 0x20100000. No graphics context was returned.
- Basicwater reached 4,122 operations and stopped at mfcr (0x3046c).
  It needs accurate condition register state. Neither trace produced a frame.

Operation counts include import stubs and measure startup progress only.

## Ping Pong first frame (supersedes the initial graphics stop above)

Tested the developer's pingpong.fake.self (SHA-256
65a4d0168fafacbb4d6bde6a51313836925e4134ba3571807dc77bcd632116a6).
From dusk/external with the normal Android tools, cross compiler and FRAMEWORK
pointing to framework-res.apk, run:

```sh
sh frame.sh /path/to/pingpong.fake.self
python3 retail_probe.py --homebrew SERIAL /path/to/pingpong.fake.self
adb -s SERIAL install -r build/frame/frame.apk
adb -s SERIAL shell am start -W -n org.cellarmlab.frame/android.app.NativeActivity
adb -s SERIAL logcat -d -s CellFrame:I
```

Use only a trusted guest. The locally signed diagnostic APK contains the supplied
SELF. Keep build outputs private. Uninstall with `adb -s SERIAL uninstall org.cellarmlab.frame`.

On the Zenfone the ARM interpreter reached display buffer 0 at offset 0x3c7afc0
after 2,934,642 completed interpreter operations. The program writes XRGB pixels
in guest video memory. The FIFO remained empty. The display path converts
the selected 1280 by 720 buffer to opaque RGBA and posts it to ANativeWindow.
RGB FNV-1a before Android scaling was fcc69415. The app stops on the first flip
and reuses those pixels on redraw. This verifies the title menu only.

The implementation models a single context, a fixed video mode, 64 MiB local
memory and disconnected pads. No command wrap, RSX draw execution, shader
translation, event delivery, audio or continuous game loop is verified here.
A nonempty command stream is diagnostic only and prevents first-flip success.
The high-address interpreter budget is 100 million operations. Floating point
uses host arithmetic and does not model PS3 exceptions or exact rounding.

## Continuous Ping Pong on Android

This supersedes the first-flip Android behavior above. Use the same frame.sh
build and install steps. The regular CLI still stops on the first flip.
Android resumes the guest at the next instruction on each Choreographer tick.
The app pauses when backgrounded. The first virtual controller reads one touch.
Hold the upper or lower part of the left 45% for Up or Down, tap the top
right corner for Circle, and tap elsewhere on the right for Cross.
Select Başlat and then Bota Karşı for the bot match. There is no second pad.

For an automated ARM run, build with
`HOMEBREW_HIGH=1 PAD_SMOKE_TEST=1 sh build.sh` and use the homebrew probe.
The test selects the default bot match, holds Up briefly and stops after
2,600 flips. Check that no fault occurred and count the Guest flip lines.
The first nine 720p XRGB FNV-1a values from the optimized and reference
runs were identical:

    b30a68e5 b5dde405 b5dde405 b5dde405 6eca9afa
    5599117e 8eec3ac8 6625a261 c8510cf4

The optimized interpreter recognizes a repeated word fill and an opaque
scaled row copy, checks the guest code and address bounds, and otherwise
uses individual instructions. No guest artwork is generated by the host.
Frame log entries after the first show the elapsed milliseconds per 10
frames. Only the direct guest framebuffer path is supported. This is a
single-game result and does not predict general RSX performance.

## Basicwater on Android

Use the same prerequisites as Cell Lab Frame, with the trusted developer
release named basicwater.fake.self (SHA-256
2dd4b7b5eb94da0bba607fb675c21a0cf6e3ad8dd25ff8a036c1ca84b3f06768).

```sh
sh frame.sh /path/to/basicwater.fake.self
adb -s SERIAL install -r build/frame/frame.apk
adb -s SERIAL shell am start -W -n org.cellarmlab.flight/android.app.NativeActivity
```

The file name selects the flight control layout and a separate Android package.
The APK embeds the supplied executable. Keep it local. The two apps can coexist.
The flight app logs elapsed time for ten frames after the first frame.

Hold the upper right 28% for throttle up and lower right for throttle down.
In the middle 40% hold above or below center for pitch up or down. Hold
the far left 16% or the strip from 56% to 72% of screen width to roll
left or right. Input is single-touch. No other controller actions are mapped.

The ARM runner executes the guest's PowerPC code, handles startup semaphore
labels and consumes indexed triangle commands on flip. The software renderer
uses the game's vertex and index buffers, matrix constants and overlay geometry.
It approximates shader effects based on vertex layout and pass order. There
is no general RSX shader translation, texture sampling, accurate near-plane
clipping or sound. The sky, sea, lighting and terrain are approximate.
On the Snapdragon 636, ten frames took about 3.2 seconds in the initial
chase view. Throttle increased from 0% to 10% during an Android input test.
A complete flight has not been verified.
