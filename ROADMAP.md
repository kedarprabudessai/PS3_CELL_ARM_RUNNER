# From the Dusk prototype to an emulator

The baseline tag is `experiments-01-12`. Keep the previous measurements reproducible as the runtime evolves.

1. **Completed · Separate the loader from Dusk.** [ARM loader checks](dusk/tests/README.md) cover a second guest, zero-filled data, redirected entry and malformed inputs.
2. **Completed · Build differential tests.** [Experiment 14](dusk/tests/README.md) covers both guest CPUs, memory limits, branches, unsupported words and independent output checks.
3. **Completed · Model guest services.** [Experiment 15](dusk/SERVICES.md) documents the lab ABI and exercises queued transfers, tag masks and channel suspension across both engines.
4. **Partial · Expand graphics coverage.** [Orbit 16](dusk/orbit/README.md) checks a small shader subset, depth, texture, camera, saved commands and live presentation. Touch verified on an unlocked phone. Tide connects guest geometry to these features.
5. **Partial · Integrated guest.** [Tide 17](dusk/tide/README.md) runs a separately assembled lab ELF with touch, simulated gamepad input, audio and live presentation. Next test a separately authored homebrew executable, external controller and longer sustained loads.
6. **Partial · External guest execution.** [Experiment 18](dusk/external/README.md) loads test ELFs at runtime, checks descriptor entry, models three system calls and compares SPU worker counts. Next validate independently produced homebrew, module imports and process startup. Disc inspection is read-only.
7. **Partial · Startup diagnostics.** [Experiment 19](dusk/external/STARTUP.md) supports limited unencrypted SELF fixtures, allocation services and firmware package inspection. Protected retail payloads stop before guest mapping. PRX import resolution and process initialization remain open.
8. **Partial · Process startup.** [Relay 20](dusk/external/relay/README.md) checks cooperative threads, function import bindings, module state and a known-code ARM cache. Next validate a separately authored application with additional imports and TLS. Protected retail startup remains unresolved.
