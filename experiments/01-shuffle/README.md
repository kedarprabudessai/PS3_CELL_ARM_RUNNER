# A one-opcode Cell-to-Arm experiment

Historical vector baseline. Use this when checking byte order or shuffle semantics before changing the current ARM translation path.

[Developer guide](../../DEVELOPMENT.md) · [Current project status](../../README.md)

Run sh run.sh on Linux x86-64 with AVX2, Python 3.9+, GCC, binutils, binutils-aarch64-linux-gnu and qemu-user. Run in a writable copy. It regenerates all inputs and outputs except the recorded negative checks. No game or firmware files are used.

translate.py reads two synthetic big-endian SPU instructions, decodes the four 7-bit register fields and emits A64 assembly. arm.s supplies a register bank, constants and checks. Both test instructions overwrite an input, with different alias patterns. ARM is executed functionally by QEMU using its Cortex-A76 model. On a physical AArch64 Linux system the statically linked test-arm can be run directly after building. Success is exit code 0. This is a correctness test, not an ARM timing test.

vectors.py implements the scalar reference from IBM SPU ISA v1.2, p.116, table 5-1. Every byte selector occurs in every lane across 4,096 deterministic inputs. A separate bounded case uses the low five bits only. For each case there are 65,536 byte comparisons per architecture. Negative controls recorded in negative.txt flipped bit 0 of the first expected byte at file offset 48 or 80, rebuilt the ARM executable and confirmed both tests exited 1.

General case: clear bits 5 and 6, leave bit 7 to force an out-of-range zero in TBL. A second lookup uses the top three bits to generate the special constants. OR combines disjoint results. The bounded case uses one TBL only when all selector bytes are known to be 0..31. With registers in memory add three loads and one store per case. Constants are set outside the loop. The representation preserves guest byte order. Other operations may need lane conversion.

x86.c is an independent AVX2 implementation. Its two timed loops use different mask sets with a dependency chain and cached input. These single-run CPU times are illustrative only. They include loop work and exclude decoding, guest register loads, DMA and graphics. They cannot predict FPS or rank Arm against x86.

Next test: translate a whole SPU loop from a freely distributable program. Validate final local store and register state, then measure on physical hardware with and without keeping live vectors in registers. Separately measure transfer waits, PPU time and GPU time. No commercial title was tested.

References
- https://moss.csc.ncsu.edu/~mueller/cluster/ps3/SDK3.0/docs/arch/SPU_ISA_v1.2_27Jan2007_pub.pdf#page=116
- https://developer.arm.com/-/media/Arm%20Developer%20Community/PDF/Neon%20Programmers%20Guide/102159_0104_01_CodingForNeon.pdf
