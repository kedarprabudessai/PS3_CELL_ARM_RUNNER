# Experiment 20 · Relay

Relay isolates import and scheduling behavior with a small fixture. Run its commands from dusk/external. Compare failures with the separate homebrew import dispatcher in retail.h.

[Developer guide](../../../DEVELOPMENT.md) · [Current project status](../../../README.md)

Relay is a separately linked, original PowerPC64 test application. GCC 13 emits 32-bit PowerPC assembly for a freestanding C hash function. The assembler and linker package it with a hand-written entry point, import stubs and code/TOC descriptors. The runner does not embed Relay. We have not validated this application on a PS3 or run a third-party title.

## Startup sequence

1. The loader locates the process PRX parameter segment, checks the magic and validates module names, function counts, identifier arrays and writable slots. The supported layout uses 44-byte module records with function imports only.
2. Six high-level bindings supply string length, thread creation and exit, and load, query and unload operations for one optional module. The PNG module test tracks state only. No PNG decoder or Sony firmware runs. The update package scan identifies SCE-wrapped flash packages without installing them.
3. A parent starts a worker and blocks on join. The worker yields, resumes, computes a 32-bit hash and returns it through thread exit. The parent checks module state and prints the joined value as eight big-endian bytes. Tests independently compute the expected results in Python.
4. The scheduler handles up to four cooperative guest contexts with separate 64 KiB stacks in flat RAM. It bounds each dispatch to 100,000 instructions and the run to 256 scheduling turns. Priorities, full error semantics, TLS, preemption, variable imports and general PRX relocation remain open.

Encoding references include [RPCS3 process and import layouts](https://github.com/RPCS3/rpcs3/blob/master/rpcs3/Emu/Cell/PPUModule.cpp), [PSL1GHT thread and string exports](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/sprx/liblv2/exports.h) and [module exports](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/sprx/libsysmodule/exports.h).

## Zenfone measurements

Relay passed five input strings as ELF and the default string in two unencrypted SELF encodings. Invalid libraries, IDs, magic, read-only slots, unsupported module requests, self-join, oversized stacks and invalid entry descriptors were rejected. The guest instruction additions include STWU, RLWINM, ANDI., OR with record, CMPWI equality and BCTR. Only the condition bits used by these programs are modeled.

Tide uses a separate cache experiment. For its known code, the build generates one ahead-of-time translation and an exact text key. The runner checks the entry point, segment layout and executable bytes before selecting it. Modified code missed the cache. General guest programs still use the interpreter.

The [recorded comparison](../results/bench.csv) alternates eight 240-frame blocks in interpreter, cached, cached, interpreter order twice. All 1,920 command fingerprints and 64 sampled image fingerprints matched Experiment 17. One worker ran at 960 × 540 offscreen.

| Median elapsed time | Interpreter | Cached |
|---|---:|---:|
| Guest processing through vertex upload | 4.083 ms | 1.266 ms |
| Entire frame through glFinish | 6.430 ms | 4.181 ms |

The full-frame median fell by 35%. These measurements exclude display presentation and apply only to Tide. No retail game instructions were executed.

## Reproduce

From dusk/external, use the [existing ARM tools](../README.md) plus powerpc64-linux-gnu-gcc-13 and its assembler and linker. Use a dedicated Android test device and trusted fixtures.

```sh
sh build.sh
sh relay/build.sh
python3 relay/test.py "$SERIAL"
python3 run.py "$SERIAL" bench compare
python3 check.py results
```

To check freshly collected files with the full suite, also generate the paced run with `python3 run.py "$SERIAL" stress` and use `python3 check.py build`. The repository verifier checks the archived benchmark. Relay itself requires the device tests.
