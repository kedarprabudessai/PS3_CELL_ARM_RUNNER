# Experiment 17 · Tide

Tide tests the original guest, translated SPU jobs, input and audio together. Its timing and audio results apply to Tide. Basicwater currently runs silently.

[Developer guide](../../DEVELOPMENT.md) · [Current project status](../../README.md)

![Tide at the same animation phase in both modes](../../media/Tide.png)

Tide is an original lab program assembled separately as a big-endian PowerPC64 ELF. It uses Dusk's two private services. Six translated SPU jobs run sequentially on ARM64 and update 84 columns. The PPE writes depth, begin/end, colour, UV and position packets into guest memory. Orbit validates and draws 1,008 triangles per frame. The new fragment ADD form combines texture unit 0 with diffuse colour in the second mode.

A tap or gamepad A event reverses the camera and changes modes. The host supplies a motion table offset in r3 and a button word at 0x90004. The guest writes a pitch at 0x90000. The host supplies camera uniforms, texture, shader selection and 100 ms PCM16 synthesis at 48 kHz. The compiled PPE path and interpreter both use the same embedded ELF. The SPU kernel is the existing Dusk layer program.

## Zenfone Max Pro M1 results

- Two 240-frame captures matched the same digest. Each covers 120 phases per mode. On device, translated and interpreted execution produced identical guest RAM after each phase. Both engines share service and DMA code.
- The independent Python check rebuilt all 725,760 vertices per capture from the original assets and motion table. It checked both tone buffers and eight distinct 960 × 540 images. On device, those eight images matched the reference GLSL byte for byte.
- In the 2160 × 1080 window, the injected tap at frame 303 selected 660 Hz and the injected Android gamepad A event at frame 522 restored 440 Hz. AAudio reported 4,800 then 9,600 frames read. Speaker output and a physical gamepad were not measured.
- The app logged 780 swaps by 13,068 ms, averaging 59.61 swaps/s from the first sample. SurfaceFlinger measured 59.99 fps across its final 127 timestamps. The temporary package was removed.

This measures a short, trusted lab workload. The ELF is embedded at build time and the new program uses a private ABI. An external PS3 homebrew binary, firmware, commercial game compatibility and sustained performance remain untested.

## Reproduce

Run `python3 tools/verify.py` from the repository root for offline verification. The compressed readback contains 240 big-endian streams, eight RGBA images and two PCM buffers. The digest covers the ordered SHA-256 hashes of those records. Offline verification replays recorded outputs without executing the guest.

For a fresh run, use the [Orbit build dependencies](../orbit/README.md) plus PowerPC64 binutils. From dusk/tide set SERIAL to the test device, then run the following commands.

```sh
INC=/usr/include FRAMEWORK=/usr/share/android-framework-res/framework-res.apk sh build.sh
python3 capture.py "$SERIAL"
python3 check.py
python3 ../orbit/present.py "$SERIAL" --tide
```

The last command temporarily installs the locally signed Android 9 test package on an unlocked phone, verifies focus before injecting input, plays two quiet tones and uninstalls the app. No phone settings are changed. Exact pixel hashes are driver specific.
