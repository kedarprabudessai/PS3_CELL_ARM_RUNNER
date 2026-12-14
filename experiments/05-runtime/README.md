# Experiment 5 • One SPU, two native hosts

Historical SPU interpreter and transfer model. Continue DMA and mailbox work with the regression fixtures in dusk/tests.

[Developer guide](../../DEVELOPMENT.md) · [Current project status](../../README.md)

The two original assembly programs were assembled and linked by GNU Binutils 2.42 configured with --target=spu. They are big-endian ELF32 SPU executables with entry at 0x200. See transform.dis and registers.dis for GNU disassembly. No Sony SDK, game, or firmware was used. The host builds embed identical ELF bytes. This prototype accepts these trusted test inputs only.

## Reproduce

Run python3 compare.py without arguments to verify the six archived binary traces, recompute the Python reference, and rebuild both CSVs. Each trace contains 60 little-endian records of eight 64-bit fields (the last eight CSV columns), with a big-endian output block following each rep 9 record. SHA256SUMS covers guest files and raw traces.

To reassemble, set AS_SPU, LD_SPU, DUMP_SPU to paths of the SPU GNU assembler, linker and objdump. Run sh guest.sh. The default paths point to the original local build. To reuse the supplied ELFs skip this step. Build on Linux with gcc supporting x86-64-v3 and aarch64-linux-gnu-gcc-13 on PATH using sh build.sh. In a fresh copy, run python3 compare.py DEVICE_SERIAL with one authorized ASUS_X00TD via adb. This overwrites traces and results. It copies one static AArch64 executable, runs it three times and removes the temporary file before laptop testing. No root required. Python assertions must be enabled.

## Coverage

The interpreter supports the exercised subset of 14 operations (IL, RDCH, WRCH, CEQ, BRZ, LQD, OR, A, ROTI, XOR, AI, BRNZ, STQD, STOP). The 128 registers hold four 32-bit words each. registers.elf writes all registers, checked in all lanes. The simulator has 256 KiB local store, 32 KiB mock external memory, a single inbound count, outbound completion, one pending aligned GET or PUT of up to 16 KiB, and a tag-mask wait-all path. Transfers complete synchronously at tag update. No real DMA timing, concurrent SPUs, OS, PPU, graphics or full channel semantics. Tests reject a truncated header and segment, unknown opcode, invalid transfer range, wrong tag mask and missing input.

transform.elf takes 1, 16 or 256 rounds from the inbound mailbox. It reads 16 KiB with GET, waits on tag 3, loads 1024 vectors, then adds 91, rotates left seven bits and XORs with -771 in every word, repeatedly. It stores the result and sends it back by PUT, waits again and reports 8 (tag bit 3). The specialized path recognizes the five precise instruction words including counter decrement and branch and performs the equivalent loop in native C vector code. It checks 1024 loop matches per invocation. This is hand specialization, not automatic recompilation.

Each host ran three batches, each with 10 repetitions per mode and workload in alternating order. The medians exclude rep 0 in each batch (27 measured trials per cell). Instruction totals count guest instructions represented, including fused operations. Timing includes execution, modeled channels and copies. It excludes ELF loading, state initialization, verification, USB and file writes. CPU frequency and scheduler were uncontrolled, and the smallest times are noisy. Every timed output was checked on-device against a C reference. All 36 archived final blocks were also checked byte for byte against a separate Python implementation. No original Cell processor was available as an independent hardware oracle.
