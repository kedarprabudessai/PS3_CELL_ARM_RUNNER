# From the Dusk prototype to an emulator

The baseline tag is `experiments-01-12`. Keep the previous measurements reproducible as the runtime evolves.

1. **Completed · Separate the loader from Dusk.** [ARM loader checks](dusk/tests/README.md) cover a second guest, zero-filled data, redirected entry and malformed inputs.
2. **Build differential tests.** Compare both guest CPUs with their interpreters across branch, endianness and memory-boundary cases. Reject unsupported encodings explicitly. Add comparisons with independent reference outputs.
3. **Model guest services.** Replace the two demo calls with a documented service interface. Exercise DMA queues, completion tags and mailbox waits across multiple workloads.
4. **Expand graphics coverage.** Add RSX state tracking and tests for shader translation, texture fetch and depth. Compare command traces and pixels against saved reference scenes.
5. **Run independently built homebrew.** Verify startup, controller input, audio and frame presentation on physical ARM hardware. Profile before choosing a minimum chipset.
