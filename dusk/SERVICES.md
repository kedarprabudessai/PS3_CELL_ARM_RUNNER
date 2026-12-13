# Experiment 15 · Guest services

Dusk uses an original, private ABI. The host owns 512 KiB of PPE-visible RAM. PowerPC register 3 starts with the byte offset of one animation phase. Register 11 selects the service invoked by `sc`. The interpreter and the compiled guest use the same dispatcher in [services.h](services.h). Unknown IDs stop the demo.

| ID | Service | Contract |
|---|---|---|
| 1 | LAB_RUN_LAYERS | Read six 16 KiB slots from 0x10000. Dispatch six SPU jobs, wait for their completion messages and copy the outputs to six slots at 0x30000. |
| 2 | LAB_SUBMIT_FIFO | Decode the prepared packet stream at 0x50000 and wait for the offscreen Vulkan draw. |

The CPU-facing interface above does not implement Sony LV2. The two calls are synchronous. The SPU service model below supports cooperative suspension and resumption in both execution paths.

## SPU channels

Each instance has a private FIFO of 16 transfer descriptors. Issuing GET or PUT snapshots the addresses, size and tag. Both addresses and the length must be multiples of 16, the length must be 16–16384 bytes, and the entire range must fit in the 256 KiB local store and 32 KiB staging area. The external high word must be zero. The model advances in order, one whole transfer per progress call. No DMA timing, interrupts, lists or background transfer threads are modeled.

| Channel | Operation |
|---|---|
| 16–20 | Set local address, external high/low, byte count and tag 0–31 |
| 21 | Enqueue 0x40 GET or 0x20 PUT |
| 22 | Select tag mask |
| 23 | Request status. 0 polls, 1 waits for any selected tag, 2 waits for all. Wait requests advance the FIFO as needed. |
| 24 | Read and consume status. A selected tag is complete only after its last pending command retires. |
| 28 | Write to the single outbound slot |
| 29 | Read from the four-slot inbound FIFO |

A zero word is valid. An unavailable channel returns IO_WAIT (-2), preserving the instruction address, register values and retired instruction count. The host can call post_input, take_output or progress, then invoke the same interpreter or compiled function again. IO_INVALID (-3) reports a channel or transfer outside this subset. The caller must arrange progress. The Dusk demo expects no stalls and treats unexpected ones as failures.

## Verify on ARM

From dusk/ run `sh tests/build.sh` followed by `qemu-aarch64 build/channel-test` for a functional preflight or `python3 tests/device.py DEVICE_SERIAL` for all physical ARM checks. The latter uploads three temporary test binaries individually and removes each afterward.

The [mail guest](tests/mail.s) queues two GETs, polls before completion, waits for one tag, then waits for both, computes four words and issues a PUT. Across 64 inputs, each engine must pause on an empty input, a full output and a second empty input. The driver compares both complete machine states at each stop and checks resulting words against a scalar formula. Additional checks cover queue capacity, repeated tag 31, alignment and memory bounds. The two engines share the service implementation, so their agreement alone does not establish hardware equivalence.
