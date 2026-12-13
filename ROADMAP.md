# From the Dusk prototype to an emulator

The baseline tag is `experiments-01-12`. Keep the previous measurements reproducible as the runtime evolves.

1. **Completed · Separate the loader from Dusk.** [ARM loader checks](dusk/tests/README.md) cover a second guest, zero-filled data, redirected entry and malformed inputs.
2. **Completed · Build differential tests.** [Experiment 14](dusk/tests/README.md) covers both guest CPUs, memory limits, branches, unsupported words and independent output checks.
3. **Completed · Model guest services.** [Experiment 15](dusk/SERVICES.md) documents the lab ABI and exercises queued transfers, tag masks and channel suspension across both engines.
4. **Expand graphics coverage.** Add RSX state tracking and tests for shader translation, texture fetch and depth. Compare command traces and pixels against saved reference scenes.
5. **Run independently built homebrew.** Verify startup, controller input, audio and frame presentation on physical ARM hardware. Profile before choosing a minimum chipset.
