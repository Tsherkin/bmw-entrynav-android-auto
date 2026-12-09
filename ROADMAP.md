# Roadmap

## Completed foundation

- [x] Build and connect the homemade ENET cable.
- [x] Establish E-Sys communication and inventory HU_ENTRYNAV privately.
- [x] Complete offline architecture and comparison-firmware research.
- [x] Develop synthetic PC/ARM receiver and media experiments in the local lab.
- [x] Extract a public, reproducible subset without vehicle data or firmware.

## Next: strengthen the public offline baseline

- [ ] Audit the broader receiver source, SDK patches and fixtures file by file; publish eligible owned components with complete third-party notices and reproducible dependency pins.
- [ ] Reproduce encrypted session, fragmentation, malformed-message and backpressure tests using only synthetic fixtures and public dependencies.
- [ ] Verify target ABI requirements against lawfully held matching software offline; keep the exact private inventory out of Git.
- [ ] Specify native display focus, decoder ownership/resize/EOS, audio routing/drift, microphone and iDrive interfaces with explicit evidence levels.
- [ ] Document transport discovery and stock USB service coexistence requirements.

## Later: interoperability and hardware gates

- [ ] Establish a real Android phone session on a PC in a separately authorized task.
- [ ] Establish a supported EntryNav execution route and demonstrate backup/restoration on suitable bench hardware.
- [ ] Design a separately authorized bench test for native display/audio/input coexistence and bounded resource use.
- [ ] Validate loss of phone, restart, stalled decoder, audio underrun and restoration of BMW functionality.

Completion requires native operation on the correct head-unit family with reproducible compatibility and recovery evidence. A QEMU demo, NBT EVO installation or generic phone emulator does not close that milestone. No ETA or claim of feasibility is implied.
