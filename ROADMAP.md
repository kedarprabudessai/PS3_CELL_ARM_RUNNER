# From the Dusk prototype to an emulator

[0.4.0 ARM64 development APK](releases/Cell-ARM-Lab-0.4.0-arm64.apk) · [Latest startup result and reproduction](dusk/external/launcher/README.md)

San Andreas reached disc metadata and graphics initialization in the ARM64 diagnostic runner. Gameplay remains unsupported.

The baseline tag is `experiments-01-12`. Keep the previous measurements reproducible as the runtime evolves.

1. **Completed · Separate the loader from Dusk.** [ARM loader checks](dusk/tests/README.md) cover a second guest, zero-filled data, redirected entry and malformed inputs.
2. **Completed · Build differential tests.** [Experiment 14](dusk/tests/README.md) covers both guest CPUs, memory limits, branches, unsupported words and independent output checks.
3. **Completed · Model guest services.** [Experiment 15](dusk/SERVICES.md) documents the lab ABI and exercises queued transfers, tag masks and channel suspension across both engines.
4. **Partial · Expand graphics coverage.** [Orbit 16](dusk/orbit/README.md) checks a small shader subset, depth, texture, camera, saved commands and live presentation. Touch verified on an unlocked phone. Tide connects guest geometry to these features.
5. **Partial · Integrated guest.** [Tide 17](dusk/tide/README.md) runs a separately assembled lab ELF with touch, simulated gamepad input, audio and live presentation. External controllers and longer sustained loads remain open.
6. **Partial · External guest execution.** [Experiment 18](dusk/external/README.md) loads test ELFs at runtime, checks descriptor entry, models three system calls and compares SPU worker counts. The homebrew milestone below extends process startup and imports. Disc inspection is read-only.
7. **Partial · Startup diagnostics.** [Experiment 19](dusk/external/STARTUP.md) supports limited unencrypted SELF fixtures, allocation services and firmware package inspection. Protected retail payloads stop before guest mapping. Later milestones cover selected function imports and process initialization.
8. **Partial · Process startup.** [Relay 20](dusk/external/relay/README.md) checks cooperative threads, function import bindings, module state and a known-code ARM cache. The homebrew runner adds initial TLS and selected system services. Protected retail startup remains unresolved.
9. **Completed · Play a homebrew match.** [Cell Lab Frame](dusk/external/STARTUP.md#continuous-ping-pong-on-android) runs Ping Pong with a virtual controller, mapped guest heap and continuous double buffering. Nine frame checksums matched before and after row-copy optimization.
10. **Partial · Basicwater 3D graphics.** [Cell Lab Flight](dusk/external/STARTUP.md#basicwater-on-android) processes indexed draws in software, displays the aircraft and instruments and accepts touch throttle input. The initial chase view ran at about 3 FPS.

## Next development tasks

1. **Profile a repeatable flight scene.** Measure interpreter, geometry, rasterization and Android presentation separately. Capture a 120-frame Open Sea baseline and verify a throttle change before and after optimization.
2. **Improve scene accuracy.** Start with near-plane clipping, depth and terrain. Check against a trusted reference from the same guest. Extend texture and shader handling beyond pass-specific approximations.
3. **Validate flight controls.** Exercise pitch and roll in flight, takeoff, pause and resume. Document missing inputs and audio before claiming full compatibility.
4. **Protect existing behavior.** Keep the Ping Pong checksums and ARM regression suites passing. Track general module loading and retail startup separately.

See the [developer guide](DEVELOPMENT.md) for source entry points, reproduction commands and validation criteria.
