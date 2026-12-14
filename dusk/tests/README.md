# PowerPC loader checkpoint

Run these tests from dusk after changes to shared instruction or memory handling. Follow them with the homebrew checks to cover guest graphics, input and frame resumption.

[Developer guide](../../DEVELOPMENT.md) · [Current project status](../../README.md)

The interpreter maps up to 16 non-overlapping PT_LOAD regions from a static, big-endian ELF64 PowerPC executable into the supplied guest RAM. The direct entry must point to four file-backed executable bytes. Loading validates the whole layout before writing guest memory. Uninitialized tails are zeroed. The AOT translator currently requires one executable region in the demo's 512 KiB address space. Both paths are intended for trusted fixtures. Neither supports function descriptors, dynamic linkage or SELF files.

The second fixture deliberately puts code at 0x14000, its entry at 0x14008 and data at 0x30000. Starting at the first instruction returns without doing the work. Correct execution adds 9 to 33 and a zero-filled word, then stores 42. Each test pre-fills that region with nonzero bytes.

From dusk/ with the AArch64 cross compiler on PATH, run these commands in order.

```sh
python3 tests/test_elf.py
sh tests/build.sh
qemu-aarch64 build/loader-test
python3 tests/device.py DEVICE_SERIAL
```

The QEMU check is optional. Only the last command requires USB debugging. The test binary is temporary. Rebuild the fixture with GNU Binutils if the guest source changes.

```sh
powerpc64-linux-gnu-as -mbig -mppc64 -o tests/offset.o tests/offset.s
powerpc64-linux-gnu-ld -z max-page-size=4096 -T tests/offset.ld -o tests/offset.elf tests/offset.o
```

On the Zenfone, interpreted and compiled execution both returned the expected stored value. The runtime rejected 19 malformed images and two invalid fetch/decode cases. The integrated scheduling build also produced 120 frames matching the archived SHA-256 values. To compare new captures, run runscale.py in a scratch copy after building, then run scaling_analysis.py there and compare frames.sha256 against the tracked version. The offline verifier checks archived traces only.

## Experiment 14 • ARM differential checks

The build and device commands above include both suites. To run the new suite under QEMU or replay the archived Zenfone output, use these commands from dusk/.

```sh
qemu-aarch64 build/diff-test >build/check.bin
python3 tests/check.py build/check.bin
python3 tests/check.py tests/zenfone.bin
python3 tests/test_decode.py
```

The two GNU-assembled fixtures use the same 256 deterministic inputs, including signed extrema and alternating zero and nonzero low bytes. The PPE fixture checks big-endian subword accesses up through the last byte of RAM. It compares output memory between interpreter and translated execution. The SPU fixture begins after its main code, branches backward and accesses the last local-store quadword using a negative displacement. It compares the complete machine state. The independent Python reference checks 96 PPE bytes and 112 SPU bytes per case. The archive stores one copy per case after on-device comparison. All 512 cases passed on the Zenfone and in the AArch64 preflight. This checks the supplied equations without claiming full Cell compatibility.

To regenerate both ELF fixtures with GNU binutils, set AS_SPU and LD_SPU to the SPU assembler and linker and run sh tests/assemble.sh. Use a scratch checkout when regenerating.

## Experiment 15 • Guest services

The device script also runs the [DMA and channel tests](../SERVICES.md). To run them separately under ARM emulation after building, use `qemu-aarch64 build/channel-test`.
