Historical hardware setup for the original shuffle test. The current Android apps use the separate build and installation procedure in the developer guide.
Developer guide: ../../../DEVELOPMENT.md
Project status: ../../../README.md

Zenfone Max Pro M1 CPU experiment
Connect your phone with a USB data cable. Enable Developer options (tap Build number seven times), enable USB debugging and authorize only your own computer. From this folder on the laptop run:
python3 check.py
Turn USB debugging off afterwards. No root or APK is required. Python 3 and adb are needed on the computer. The script checks the device and asks before it copies a static test executable to a random temporary path, runs it and attempts to remove it. Keep the cable connected. A restricted Android build may block execution.

The correctness check tests 4096 vectors per path against a Python reference for IBM SPU ISA v1.2 page 116 SHUFB. Each timed loop performs 2^24 dependent vector operations using the same bounded control mask with registers already loaded. The general loop executes full semantics. Results include loop overhead, scheduling and frequency changes. They do not measure a game, the GPU, a complete SPU, or translation overhead. No timing comparison with the earlier x86 test is valid because the loops are different.
Source included. Optional rebuild via sh build.sh on Linux with Python 3.9+ and binutils-aarch64-linux-gnu. Optional harness check with python3 check.py --simulate and qemu-user. Only the simulation was tested during preparation.

Build the temporary executable with sh build.sh before using check.py.
