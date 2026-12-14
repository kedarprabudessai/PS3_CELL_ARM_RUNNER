Historical CPU scheduling measurements. Compare worker counts within this workload. Current homebrew frame timings are measured separately.
Developer guide: ../../DEVELOPMENT.md
Project status: ../../README.md

Zenfone Max Pro M1, Android 9. Physical device. Use python3 analyse.py to summarize samples.csv. GPU limits from cmd gpu vkjson, battery temperature from dumpsys battery. CPU numbers are sample-end snapshots, not continuous affinity logs.

For a repeat on the same model, use a Linux laptop with Python 3, adb and GCC 13 AArch64 cross compiler. With USB debugging authorized, run sh build.sh then python3 run.py DEVICE_SERIAL from a separate copy of this folder. This replaces local data files. The runner creates a random temporary folder on the phone, runs only its own processes and removes their files afterward.

The 128-bit vector loops measure dependent 32-bit add and multiply, and single precision fused multiply-add with exact inputs. Each runs 2^22 iterations, with a final result check. These exercise ARM instructions, not exact SPU floating point or multiply semantics. The bank and store sweeps each add a vector constant to 2^22 vectors in repeated sequential passes through 128 and 16384 vectors respectively. Every lane is checked after each sweep. The smaller is an all-memory register file proxy, not a register allocator.

The sustained loop adds and rotates each 32-bit lane in a private 256 KiB array per process. It checks the first vector against a scalar reference at completion. Output is emitted only after checks pass. Wall times include scheduling. Independent workers, no guest synchronization or transfers. Aggregate throughput uses the union time span. First and last ten samples use summed per-worker rates, about 5 seconds each. Single-worker baseline is about 3 seconds vs 30 seconds for six workers. No workload is pinned. No thermal conclusion follows from battery readings. Vulkan limits are driver capabilities only.
